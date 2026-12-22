/* SPDX-License-Identifier: GPL-3.0-or-later
 * Local UI preference shared with experimental/native-popups. Separate from
 * experiments.json so older panels can keep reading all existing settings. */
#ifndef CC2_NATIVE_POPUPS_H
#define CC2_NATIVE_POPUPS_H
#include "sha256.h"

static const char *popup_pref = "/opt/usr/cc2-native-popups.settings";
static const char *popup_gui = "/opt/bin/ec-eeb001-gui";
static const char *popup_lib = "/opt/inst/cc2-native-display/libcc2-native-display.so";
static const char popup_on[] = "CC2_POPUPS_V1=1\n";
static const char popup_off[] = "CC2_POPUPS_V1=0\n";
static const char *const popup_pairs[][2] = {
#include "popup_candidates.h"
    {"14036478895cd972804ae6b545d4ef2a9fb9e1f2fbf101f672c1c57e2ff8d972",
     "91787a38a505834d7317bb21dd2071d299d0250c29ac3b34df465cc64e0ffcf6"},
    {"dfd49b8459de06d0cb3c7e019abd2a5b15b462996bbf682bd6d85194b8806d15",
     "34ecb6ec6803ff9e21724f655a4c33a7b2ecef09f26f2773dfc098f0346da7e9"}
};

/* Hash on first use and after a replacement only. Never hash on every poll. */
typedef struct { int valid; struct stat st; char digest[65]; } popup_cache;
static int popup_image(const char *path, popup_cache *slot) {
    struct stat st;
    if (lstat(path,&st) || !S_ISREG(st.st_mode) || st.st_size<=0 || st.st_size>8*1024*1024) return 0;
    if (slot->valid && slot->st.st_dev==st.st_dev && slot->st.st_ino==st.st_ino &&
        slot->st.st_size==st.st_size && slot->st.st_ctim.tv_sec==st.st_ctim.tv_sec &&
        slot->st.st_ctim.tv_nsec==st.st_ctim.tv_nsec) return 1;
    slot->valid=0;
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if (fd<0) return 0;
    struct stat actual;
    int ok=!fstat(fd,&actual) && S_ISREG(actual.st_mode) && actual.st_dev==st.st_dev &&
           actual.st_ino==st.st_ino && sha256_fd(fd,slot->digest);
    close(fd);
    if (ok) { slot->st=st; slot->valid=1; }
    return ok;
}
static int popup_pair_index(void) {
    static popup_cache gui, lib;
    if (!popup_image(popup_gui,&gui) || !popup_image(popup_lib,&lib)) return 0;
    for (size_t i=0;i<sizeof(popup_pairs)/sizeof(popup_pairs[0]);i++)
        if (!strcmp(gui.digest,popup_pairs[i][0]) && !strcmp(lib.digest,popup_pairs[i][1])) return (int)i+1;
    return 0;
}
static int popup_available(void) { return popup_pair_index()!=0; }

/* -1 means leave unknown data untouched. Missing preference defaults to off. */
static int popup_read(void) {
    int fd=open(popup_pref,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if (fd<0) return errno==ENOENT ? 0 : -1;
    struct stat st;
    char data[sizeof(popup_on)];
    int valid=!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_uid==geteuid() && st.st_nlink==1 &&
              !(st.st_mode&0077) && st.st_size==(off_t)sizeof(data)-1 &&
              read(fd,data,sizeof(data))==(ssize_t)sizeof(data)-1;
    close(fd);
    if (!valid) return -1;
    if (!memcmp(data,popup_on,sizeof(data)-1)) return 1;
    return !memcmp(data,popup_off,sizeof(data)-1) ? 0 : -1;
}
static int popup_store(int enabled) {
    int old=popup_read();
    if (old<0 || (enabled!=0 && enabled!=1)) return 0;
    if (old==enabled) return 1;
    char name[256];
    int n=snprintf(name,sizeof(name),"%s.XXXXXX",popup_pref);
    if (n<0 || (size_t)n>=sizeof(name)) return 0;
    int fd=mkstemp(name);
    if (fd<0) return 0;
    int ok=!fchmod(fd,0600) &&
        write(fd,enabled ? popup_on : popup_off,sizeof(popup_on)-1)==(ssize_t)sizeof(popup_on)-1 &&
        !fsync(fd);
    if (close(fd)) ok=0;
    if (!ok || popup_read()!=old || rename(name,popup_pref)) { unlink(name); return 0; }
    return popup_read()==enabled;
}
#endif
