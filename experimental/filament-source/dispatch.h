/* Native integration contract for serial, same-controller callbacks. No polling.
 * This module contains no firmware patch or hardware access. */
#ifndef CC2_SOURCE_DISPATCH_H
#define CC2_SOURCE_DISPATCH_H
#include "job_source.h"
struct fs_operation {
    fs_id token;
    enum fs_origin via;
};
struct fs_file {
    fs_id generation;
    fs_id s9;
};
/* Store this value on the GUI request or 1020 copy object, not in a global
 * "last operation". Transfer the value on its 11020 continuation. */
static inline struct fs_operation fs_begin(struct fs_context *c,enum fs_origin via) {
    return (struct fs_operation){fs_request(c,via),via};
}
static inline void fs_failed(struct fs_context *c,struct fs_operation *op) {
    if (op->token && c->pending.token==op->token) c->pending=(struct fs_ticket){0};
    op->token=0;
}
static inline struct fs_file fs_loaded(struct fs_context *c,struct fs_operation *op,
                                       int verified_continuation) {
    fs_id t=op?op->token:0;
    int match=op && op->via==c->pending.via && verified_continuation==1;
    if (op) op->token=0;
    return (struct fs_file){fs_open(c,t,match),0};
}
/* Scope must be established by the VirtualSD line dispatcher, not by a web
 * command, text search or a nested cleanup elsewhere. */
static inline void fs_s9_enter(struct fs_context *c,struct fs_file *f,int direct_sd_s9) {
    if (f->s9) fs_invalidate(c);
    f->s9=direct_sd_s9==1 && fs_matches(c,f->generation) &&
          c->job.phase==FS_RUNNING ? f->generation:0;
}
static inline void fs_s9_leave(struct fs_file *f) { f->s9=0; }
static inline enum fs_decision fs_step(struct fs_context *c,struct fs_file *f,
                                        int exact_residual_step) {
    if (!f || !f->s9 || f->s9!=f->generation || exact_residual_step!=1)
        return FS_KEEP_UNRELATED;
    return fs_cleanup(c,f->generation,FS_FILE_S9_RESIDUAL);
}
#endif
