/* Per-controller state. All transitions run on the serialized print dispatcher.
 * A request handle travels with the actual operation, including the async copy.
 * Zero is never a handle. No persistence and no inference from a live link. */
#ifndef CC2_JOB_SOURCE_H
#define CC2_JOB_SOURCE_H

typedef unsigned long long fs_id;
/* FS_NATIVE_FDS is bound at the native open. It is not a request origin. */
enum fs_origin { FS_NONE, FS_PANEL, FS_TOUCH_SINGLE, FS_TOUCH_MULTI, FS_API_1020, FS_DIRECT,
                 FS_NATIVE_FDS };
enum fs_feed { FS_UNKNOWN, FS_EXTERNAL, FS_CANVAS, FS_CONFLICT };
enum fs_map { FS_ABSENT, FS_EMPTY_NOT_APPLIED, FS_CLEARED, FS_TRAYS, FS_REJECTED };
enum fs_phase { FS_IDLE, FS_OPEN, FS_RUNNING, FS_PAUSED, FS_DONE };
enum fs_scope { FS_MANUAL, FS_OTHER, FS_FILE_S9_RESIDUAL };
enum fs_link { FS_NO_SAMPLE, FS_UP, FS_DOWN };
enum fs_decision {
    FS_KEEP_UNRELATED, FS_KEEP_UNKNOWN, FS_KEEP_CONFLICT, FS_KEEP_LOSS,
    FS_KEEP_CANVAS, FS_SKIP_EXTERNAL
};
struct fs_ticket {
    fs_id token;
    enum fs_origin via;
    enum fs_feed source;
    int prepared, lost;
};
struct fs_job {
    fs_id generation;
    enum fs_phase phase;
    enum fs_origin via;
    enum fs_feed source;
    int lost, uncertain, consumed;
};
struct fs_context {
    fs_id issued;
    struct fs_ticket pending;
    struct fs_job job;
    enum fs_link link;
};

/* The caller must pass zero if it cannot carry the handle through a callback.
 * Never reconstitute a handle from a filename, an MQTT timestamp or global state. */
static inline fs_id fs_next(struct fs_context *c) {
    return c->issued == ~(fs_id)0 ? 0 : ++c->issued;
}
static inline void fs_invalidate(struct fs_context *c) {
    c->pending=(struct fs_ticket){0};
    if (c->job.phase>=FS_OPEN && c->job.phase<=FS_PAUSED) c->job.uncertain=1;
}
static inline fs_id fs_request(struct fs_context *c, enum fs_origin via) {
    if (c->pending.token || (c->job.phase>=FS_OPEN && c->job.phase<=FS_PAUSED)) {
        fs_invalidate(c);
        return 0;
    }
    if (via<FS_PANEL || via>FS_DIRECT) return 0;
    c->pending=(struct fs_ticket){.token=fs_next(c),.via=via};
    return c->pending.token;
}
static inline void fs_link_event(struct fs_context *c, enum fs_link link, int native_lost) {
    if (native_lost || (c->link==FS_UP && link==FS_DOWN)) {
        if (c->pending.token) c->pending.lost=1;
        if (c->job.phase>=FS_OPEN && c->job.phase<=FS_PAUSED) c->job.lost=1;
    }
    if (link!=FS_UP && link!=FS_DOWN) fs_invalidate(c);
    c->link=link;
}
static inline int fs_prepare(struct fs_context *c, fs_id token, enum fs_map effect,
                             enum fs_feed choice) {
    struct fs_ticket *p=&c->pending;
    if (!token || token!=p->token || p->prepared || effect==FS_REJECTED) {
        fs_invalidate(c);
        return 0;
    }
    p->prepared=1;
    if (effect==FS_TRAYS)
        p->source=(choice==FS_EXTERNAL || choice==FS_CONFLICT) ? FS_CONFLICT : FS_CANVAS;
    else if (effect==FS_CLEARED && choice==FS_EXTERNAL)
        p->source=FS_EXTERNAL;
    else if (choice==FS_CANVAS || choice==FS_CONFLICT)
        p->source=choice==FS_CONFLICT || effect==FS_CLEARED ? FS_CONFLICT : FS_CANVAS;
    return 1;
}
/* Touchscreen. The single-object reset alone carries no external selection.
 * Only pass an explicit flag if this same request issued it successfully. */
static inline int fs_display_ready(struct fs_context *c, fs_id token, int used,
                                   enum fs_map effect) {
    if ((c->pending.via!=FS_TOUCH_MULTI && c->pending.via!=FS_TOUCH_SINGLE) ||
        used < -1 || used > 1) { fs_invalidate(c); return 0; }
    return fs_prepare(c,token,effect,used==1?FS_CANVAS:used==0?FS_EXTERNAL:FS_UNKNOWN);
}
/* 1020 -> copy completion -> 11020. An empty vector is a no-op on stock.
 * An explicit reset must be acknowledged independently for this transaction. */
static inline int fs_slicer_ready(struct fs_context *c, fs_id token, enum fs_map effect,
                                  int explicit_external) {
    if (c->pending.via!=FS_API_1020 && c->pending.via!=FS_DIRECT && c->pending.via!=FS_PANEL) {
        fs_invalidate(c); return 0;
    }
    return fs_prepare(c,token,effect,explicit_external==1?FS_EXTERNAL:FS_UNKNOWN);
}
/* Successful _load_file / set_current_file. The caller stores the returned
 * generation on that VirtualSD execution. A fresh open always starts clean. */
static inline fs_id fs_open(struct fs_context *c, fs_id token, int same_request) {
    struct fs_ticket p=c->pending;
    int valid=token && token==p.token && p.prepared && same_request==1 &&
              (c->job.phase==FS_IDLE || c->job.phase==FS_DONE);
    c->pending=(struct fs_ticket){0};
    c->job=(struct fs_job){.generation=fs_next(c),.phase=FS_OPEN,.via=valid?p.via:FS_NONE,
                          .source=valid?p.source:FS_UNKNOWN,.lost=valid && p.lost,.uncertain=!valid};
    return c->job.generation;
}
static inline int fs_matches(const struct fs_context *c,fs_id generation) {
    return generation && generation==c->job.generation;
}
/* After note_start returns successfully and before prepare or the first line. */
static inline void fs_started(struct fs_context *c,fs_id generation,int power_resume) {
    if (!fs_matches(c,generation)) return;
    if (power_resume) {
        c->job.uncertain=1;
        c->job.source=FS_UNKNOWN;
    }
    if (c->job.phase==FS_OPEN || c->job.phase==FS_PAUSED) c->job.phase=FS_RUNNING;
}
static inline void fs_pause(struct fs_context *c,fs_id generation) {
    if (fs_matches(c,generation) && c->job.phase==FS_RUNNING) c->job.phase=FS_PAUSED;
}
static inline void fs_finish(struct fs_context *c,fs_id generation) {
    if (fs_matches(c,generation)) c->job.phase=FS_DONE;
}
static inline void fs_extrusion(struct fs_context *c,fs_id generation,int tray) {
    if (!fs_matches(c,generation) || c->job.phase!=FS_RUNNING || tray<0 || tray>3) return;
    if (c->job.source==FS_EXTERNAL) c->job.source=FS_CONFLICT;
    else if (c->job.source==FS_UNKNOWN) c->job.source=FS_CANVAS;
}
/* Only at the canonical residual step of the current file's S9.
 * Event adapter calls the original function for every result except SKIP. */
static inline enum fs_decision fs_cleanup(struct fs_context *c,fs_id generation,enum fs_scope scope) {
    struct fs_job *j=&c->job;
    if (!fs_matches(c,generation) || j->phase!=FS_RUNNING || scope!=FS_FILE_S9_RESIDUAL ||
        j->consumed) return FS_KEEP_UNRELATED;
    j->consumed=1;
    if (j->source==FS_CONFLICT) return FS_KEEP_CONFLICT;
    if (j->lost) return FS_KEEP_LOSS;
    if (j->uncertain || (c->link!=FS_UP && c->link!=FS_DOWN)) return FS_KEEP_UNKNOWN;
    return j->source==FS_EXTERNAL ? FS_SKIP_EXTERNAL :
           j->source==FS_CANVAS ? FS_KEEP_CANVAS : FS_KEEP_UNKNOWN;
}
#endif
