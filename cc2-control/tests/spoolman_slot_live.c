/* Driver for test_spoolman_slot_live.py: runs real sync cycles of CC2 Control against a real Spoolman.
 * usage: spoolman_slot_live <url> <key> <cycles> <spoolman id>:<slot> ...   (slot 0..3 Canvas, 4 external, -1 none)
 * Every listed Spoolman spool is linked to a local spool and put into its slot; Spoolman's other spools are imported by
 * the sync itself. Prints one line per cycle: result written cleared pending (the slot field status). */
#define _GNU_SOURCE
#include <stdatomic.h>
#include <stdlib.h>
#include <pthread.h>
#include <errno.h>
#define main cc2_main_original
#include "../src/main.c"
#undef main

static void sleep_ms(long ms) { struct timespec ts = {ms / 1000, (ms % 1000) * 1000000L}; nanosleep(&ts, NULL); }

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: %s url key cycles [id:slot ...]\n", argv[0]); return 2; }
    char path[64];
    snprintf(path, sizeof(path), "spoolman-slot-live-%ld.json", (long)getpid());
    spools_path = path; unlink(path);
    memset(&spools, 0, sizeof(spools));
    spools.job.last_tray = -1;
    spools_available = 1;
    spools.enabled = 1;
    spools.spoolman_enabled = 1;
    spools.spoolman_slot_sync = 1;
    snprintf(spools.spoolman_url, sizeof(spools.spoolman_url), "%s", argv[1]);
    snprintf(spools.spoolman_slot_key, sizeof(spools.spoolman_slot_key), "%s", argv[2]);
    if (!spoolman_slot_key_ok(spools.spoolman_slot_key)) { fprintf(stderr, "bad key\n"); return 2; }
    for (int i = 4; i < argc; ++i) {
        char id[SPOOLMAN_ID_MAX + 1]; int slot;
        if (sscanf(argv[i], "%15[0-9]:%d", id, &slot) != 2 || slot < -1 || slot >= SPOOL_SLOTS) { fprintf(stderr, "bad %s\n", argv[i]); return 2; }
        spool_entry *sp = &spools.spools[spools.count++];
        snprintf(sp->id, sizeof(sp->id), "live%012d", i);
        snprintf(sp->material, sizeof(sp->material), "PLA");
        snprintf(sp->color, sizeof(sp->color), "#808080");
        sp->diameter = 1.75; sp->density = 1.24; sp->net = 1000; sp->remaining = 1000; sp->spoolman_base = -1;
        snprintf(sp->spoolman_id, sizeof(sp->spoolman_id), "%s", id);
        if (slot >= 0) spool_copy_id(spools.slots[slot].spool, sp->id);
    }
    long long now = 0;
    for (int c = 0; c < atoi(argv[3]); ++c) {
        now += SPOOLMAN_TICK_MS;
        spoolman_tick(now);
        for (int i = 0; i < 40000; ++i) {
            pthread_mutex_lock(&spoolman_outbox_mutex);
            int running = spoolman_worker_running;
            pthread_mutex_unlock(&spoolman_outbox_mutex);
            if (!running) break;
            sleep_ms(5);
        }
        spoolman_tick(now + 1);
        pthread_mutex_lock(&spoolman_status_mutex);
        spoolman_status_t st = spoolman_status;
        pthread_mutex_unlock(&spoolman_status_mutex);
        printf("%s %s %d %d %d %s\n", spoolman_slot_result_name[st.slot_result], spoolman_reason_name[st.reason], st.slot_written,
               st.slot_cleared, st.slot_pending, st.slot_choice[0] ? st.slot_choice : "-");
        fflush(stdout);
    }
    unlink(path);
    return 0;
}
