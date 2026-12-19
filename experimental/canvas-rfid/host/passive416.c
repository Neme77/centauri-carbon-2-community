#define _GNU_SOURCE
#include "rfid_guard.h"
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/mman.h>
#ifndef RF_NATIVE_TEST
#include "sha256.h"
#include "arm_patch.h"
#endif
#ifdef CC2_NATIVE_STOCK13
#include "../../firmware-port/native_profile13.h"
#define RF_NATIVE_SHA256 CC2_NATIVE13_SHA256
#define RF_PARSE_ADDRESS CC2_NATIVE13_RFID_PARSE
#define RF_STATE_ADDRESS CC2_NATIVE13_RFID_STATE
#define RF_READ_ADDRESS CC2_NATIVE13_RFID_READ
#define RF_RESET_ADDRESS CC2_NATIVE13_RFID_RESET
#else
#define RF_NATIVE_SHA256 "19712b5943b10bb8cb6aab9a4ed498ee962b28538b23c91b7ed003eb9e590745"
#define RF_PARSE_ADDRESS 0x5c7074
#define RF_STATE_ADDRESS 0x5e4df0
#define RF_READ_ADDRESS 0x5c4a44
#define RF_RESET_ADDRESS 0x4a4f48
#endif
static pthread_mutex_t rf_lock = PTHREAD_MUTEX_INITIALIZER;
static rf_native_fn rf_original_parse, rf_original_state;
typedef int (*rf_read_fn)(void *, int);
static rf_read_fn rf_original_read;
typedef void (*rf_reset_fn)(void *);
static rf_reset_fn rf_original_reset;
/* Quarantine is a pure forwarding filter. It has no capture capability,
 * filesystem marker, journal parser, random nonce or IPC directory.
 * The counter rejects a read crossing a state/reset transition. */
static uint64_t rf_epoch = 1;
static uint64_t rf_data_sequence;
static uintptr_t rf_data_owner;
static enum rf_kind rf_data_kind;
static unsigned rf_read_active;

static void rf_invalidate(void) {
    pthread_mutex_lock(&rf_lock);
    ++rf_epoch;
    pthread_mutex_unlock(&rf_lock);
}
void cc2_rfid_state_changed(void *owner, const void *value) {
    rf_invalidate();
    rf_original_state(owner, value);
}
void cc2_rfid_stats_reset(void *owner) {
    rf_invalidate();
    rf_original_reset(owner);
}
void cc2_rfid_parse(void *owner, const void *vector) {
    struct rf_route route;
    pthread_mutex_lock(&rf_lock);
    int prepared = rf_prepare(NULL, vector, 0, &route);
    rf_data_owner = (uintptr_t)owner;
    rf_data_kind = prepared ? route.kind : RF_MALFORMED;
    rf_data_sequence++;
    pthread_mutex_unlock(&rf_lock);
    if (prepared) rf_original_parse(owner, route.forward);
}
/* Stock's sole caller marks the spool as detected when this returns true.
 * ACK-only success must not expose an older RFIDData object as a new spool. */
int cc2_rfid_read(void *owner, int wait) {
    if (__sync_lock_test_and_set(&rf_read_active, 1)) return 0;
    pthread_mutex_lock(&rf_lock);
    uint64_t before = rf_data_sequence, epoch = rf_epoch;
    pthread_mutex_unlock(&rf_lock);
    int acknowledged = rf_original_read(owner, wait);
    pthread_mutex_lock(&rf_lock);
    int accepted = acknowledged && wait == 1 && rf_epoch == epoch &&
                   rf_data_sequence == before + 1 && rf_data_owner == (uintptr_t)owner &&
                   rf_data_kind == RF_ELEGOO;
    pthread_mutex_unlock(&rf_lock);
    __sync_lock_release(&rf_read_active);
    return accepted;
}

#ifndef RF_NATIVE_TEST
_Static_assert(sizeof(void *) == 4, "qualified ARM32 only");
struct rf_patch {uintptr_t address; unsigned char prefix[8]; uintptr_t replacement;};
static struct rf_patch rf_patches[] = {
    {RF_PARSE_ADDRESS, {0xf0,0x48,0x2d,0xe9,0x14,0xb0,0x8d,0xe2}, 0},
    {RF_STATE_ADDRESS, {0x10,0x48,0x2d,0xe9,0x08,0xb0,0x8d,0xe2}, 0},
    {RF_READ_ADDRESS, {0x10,0x48,0x2d,0xe9,0x08,0xb0,0x8d,0xe2}, 0},
    {RF_RESET_ADDRESS, {0x10,0x48,0x2d,0xe9,0x08,0xb0,0x8d,0xe2}, 0}
};
#define RF_PATCH_COUNT (sizeof(rf_patches)/sizeof(rf_patches[0]))
__attribute__((constructor)) static void rf_activate(void) {
    char path[512], digest[65];
    ssize_t length = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (length < 0) return;
    path[length] = 0;
    /* Helpers inherited from a launcher must remain untouched. */
    if (strcmp(path, "/opt/usr/cc2-reactor-runtime-v2/elegoo_printer")) return;
    /* Only native image and runtime integrity remain mandatory. */
    if (geteuid() != 0) _exit(125);
    int fd = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
    if (fd < 0) _exit(125);
    int valid = sha256_fd(fd, digest); close(fd);
    if (!valid || strcmp(digest, RF_NATIVE_SHA256)) _exit(125);
    for (unsigned i = 0; i < RF_PATCH_COUNT; i++) if (memcmp((const void *)rf_patches[i].address, rf_patches[i].prefix, 8)) _exit(125);
    long page = sysconf(_SC_PAGESIZE);
    if (page < 4096 || (page & (page - 1))) _exit(125);
    unsigned char *trampolines = mmap(NULL, (size_t)page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (trampolines == MAP_FAILED) _exit(125);
    for (unsigned i = 0; i < RF_PATCH_COUNT; i++) {
        memcpy(trampolines + i * 16, rf_patches[i].prefix, 8);
        rf_jump(trampolines + i * 16 + 8, rf_patches[i].address + 8);
    }
    if (mprotect(trampolines, (size_t)page, PROT_READ | PROT_EXEC)) _exit(125);
    void *entry = trampolines; memcpy(&rf_original_parse, &entry, sizeof(entry));
    entry = trampolines + 16; memcpy(&rf_original_state, &entry, sizeof(entry));
    entry = trampolines + 32; memcpy(&rf_original_read, &entry, sizeof(entry));
    entry = trampolines + 48; memcpy(&rf_original_reset, &entry, sizeof(entry));
    rf_native_fn parse = cc2_rfid_parse, state = cc2_rfid_state_changed;
    memcpy(&rf_patches[0].replacement, &parse, sizeof(parse));
    memcpy(&rf_patches[1].replacement, &state, sizeof(state));
    rf_read_fn read_hook = cc2_rfid_read;
    memcpy(&rf_patches[2].replacement, &read_hook, sizeof(read_hook));
    rf_reset_fn reset_hook=cc2_rfid_stats_reset;
    memcpy(&rf_patches[3].replacement,&reset_hook,sizeof(reset_hook));
    for (unsigned i = 0; i < RF_PATCH_COUNT; i++) {
        uintptr_t base = rf_patches[i].address & ~((uintptr_t)page - 1);
        if (mprotect((void *)base, (size_t)page, PROT_READ | PROT_WRITE | PROT_EXEC)) _exit(125);
    }
    for (unsigned i = 0; i < RF_PATCH_COUNT; i++) rf_jump((void *)rf_patches[i].address, rf_patches[i].replacement);
    for (unsigned i = 0; i < RF_PATCH_COUNT; i++) {
        uintptr_t base = rf_patches[i].address & ~((uintptr_t)page - 1);
        if (mprotect((void *)base, (size_t)page, PROT_READ | PROT_EXEC)) _exit(125);
    }
}
#endif
