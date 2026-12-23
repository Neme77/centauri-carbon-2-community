/* Attach one handoff by value to a pending print/copy. Do not retain a
 * filename for correlation. The serial owner supplies immutable operation and
 * open-file identities, never a path hash, wall clock or a reusable fd. */
#ifndef CC2_SOURCE_HANDOFF_H
#define CC2_SOURCE_HANDOFF_H
#include "dispatch.h"
struct fs_handoff {
    struct fs_context *owner;
    struct fs_operation operation;
    fs_id request;
    int forwarded;
};
struct fs_execution {
    struct fs_context *owner;
    struct fs_file file;
    fs_id instance;
};
static inline struct fs_handoff fs_submit(struct fs_context *c,enum fs_origin via,fs_id request) {
    if (!request) { fs_invalidate(c); return (struct fs_handoff){0}; }
    return (struct fs_handoff){c,fs_begin(c,via),request,0};
}
/* A successful 11020 continuation must carry the original ticket. */
static inline int fs_forward(struct fs_handoff *h,fs_id request,int copy_ok) {
    if (!h || !h->owner) return 0;
    struct fs_context *c=h->owner;
    if (h->operation.via!=FS_API_1020 || !h->operation.token ||
        c->pending.token!=h->operation.token || !c->pending.prepared ||
        request!=h->request || copy_ok!=1 || h->forwarded) {
        fs_failed(c,&h->operation);
        return 0;
    }
    h->forwarded=1;
    return 1;
}
/* Invoke at set_current_file after a successful load. Errors call fs_failed
 * instead. Direct, uncorrelated or recovery opens still get a new generation. */
static inline struct fs_execution fs_bind(struct fs_context *c,struct fs_handoff *h,
                                          fs_id request,fs_id instance) {
    int valid=instance && request && h && h->owner==c && request==h->request &&
        (h->operation.via!=FS_API_1020 || h->forwarded==1);
    struct fs_operation *op=h && h->owner==c?&h->operation:0;
    return (struct fs_execution){c,fs_loaded(c,op,valid),instance};
}
static inline void fs_after_start(struct fs_execution *ex,fs_id instance,int power_resume) {
    if (!ex || !ex->owner || !fs_matches(ex->owner,ex->file.generation)) return;
    if (!instance || instance!=ex->instance) fs_invalidate(ex->owner);
    fs_started(ex->owner,ex->file.generation,power_resume);
}
/* Call at the single cleanup site during the file's G180 S9. No decision on
 * manual or nested cleanup. Every uncertain path invokes the original once. */
typedef int (*fs_native_cleanup)(void *);
static inline int fs_dispatch_cleanup(struct fs_context *c,struct fs_execution *ex,
        fs_id instance,int residual_site,fs_native_cleanup original,void *arg) {
    if (instance && ex && ex->owner==c && ex->instance==instance &&
        fs_step(c,&ex->file,residual_site)==FS_SKIP_EXTERNAL) return 0;
    return original(arg);
}
#endif
