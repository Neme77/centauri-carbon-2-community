#include "dispatch.h"
#define CHECK(x) do { if (!(x)) return __LINE__; } while(0)
static enum fs_decision end_step(struct fs_context *c,struct fs_file *file) {
    fs_s9_enter(c,file,1);
    enum fs_decision result=fs_step(c,file,1);
    fs_s9_leave(file);
    return result;
}
int run_case(int n) {
    struct fs_context c={0};
    struct fs_operation op;
    struct fs_file f;
    fs_link_event(&c,FS_UP,0);
    if (n<9) {
        op=fs_begin(&c,n==2||n==3 ? FS_TOUCH_SINGLE:FS_TOUCH_MULTI);
        CHECK(fs_display_ready(&c,op.token,n==2?-1:n==4?1:0,n==4?FS_TRAYS:FS_CLEARED));
        if (n==5) fs_failed(&c,&op);
        if (n==6) fs_invalidate(&c);
        if (n==7) CHECK(!fs_begin(&c,FS_API_1020).token);
        f=fs_loaded(&c,&op,n!=8);
        CHECK(end_step(&c,&f)==FS_KEEP_UNRELATED);
        fs_started(&c,f.generation,0);
        if (n==1) {
            fs_pause(&c,f.generation);
            CHECK(end_step(&c,&f)==FS_KEEP_UNRELATED);
            fs_started(&c,f.generation,0);
        }
        CHECK(end_step(&c,&f)==((n==0||n==1||n==3)?FS_SKIP_EXTERNAL:
                                 n==4?FS_KEEP_CANVAS:FS_KEEP_UNKNOWN));
        CHECK(end_step(&c,&f)==FS_KEEP_UNRELATED);
        return 0;
    }
    if (n==9) {
        f=fs_loaded(&c,0,0);
        fs_started(&c,f.generation,0);
        fs_extrusion(&c,f.generation,3);
        CHECK(c.job.source==FS_CANVAS);
        CHECK(end_step(&c,&f)==FS_KEEP_UNKNOWN);
        return 0;
    }
    op=fs_begin(&c,n==10?FS_DIRECT:n==11?FS_PANEL:FS_API_1020);
    enum fs_map effect=n==12?FS_EMPTY_NOT_APPLIED:n==13?FS_ABSENT:
                       (n==14||n==15||n==16)?FS_TRAYS:FS_CLEARED;
    CHECK(fs_slicer_ready(&c,op.token,effect,n!=14 && n!=15 && n!=10));
    struct fs_operation continuation=op;
    if (n==17) fs_failed(&c,&op);
    if (n==18) fs_link_event(&c,FS_DOWN,1);
    if (n==19) continuation.token++;
    if (n==20) fs_invalidate(&c);
    f=fs_loaded(&c,&continuation,1);
    fs_id id=f.generation;
    fs_started(&c,id,n==21);
    if (n==15 || n==22) {
        fs_link_event(&c,FS_DOWN,1);
        fs_link_event(&c,FS_UP,0);
        CHECK(c.job.lost && (n==22 || c.job.source==FS_CANVAS));
    }
    if (n==23) fs_extrusion(&c,id,2);
    if (n==24) {
        fs_finish(&c,id);
        CHECK(end_step(&c,&f)==FS_KEEP_UNRELATED);
        struct fs_file again=fs_loaded(&c,&op,1);
        CHECK(again.generation!=id);
        fs_started(&c,again.generation,0);
        CHECK(end_step(&c,&again)==FS_KEEP_UNKNOWN);
        return 0;
    }
    if (n==25) {
        fs_s9_enter(&c,&f,0);CHECK(fs_step(&c,&f,1)==FS_KEEP_UNRELATED);
        fs_s9_leave(&f);
        fs_s9_enter(&c,&f,1);CHECK(fs_step(&c,&f,0)==FS_KEEP_UNRELATED);
        fs_s9_leave(&f);
        CHECK(fs_step(&c,&f,1)==FS_KEEP_UNRELATED);
    }
    if (n==26) fs_link_event(&c,FS_NO_SAMPLE,0);
    if (n==27) fs_extrusion(&c,id+1,2);
    if (n==28) fs_extrusion(&c,id,-1);
    if (n==29) fs_finish(&c,id);
    if (n==30) fs_invalidate(&c);
    if (n==31) { fs_s9_enter(&c,&f,1);fs_s9_enter(&c,&f,1);fs_s9_leave(&f); }
    enum fs_decision want=FS_KEEP_UNKNOWN;
    switch(n) {
    case 11:case 25:case 27:case 28: want=FS_SKIP_EXTERNAL;break;
    case 14: want=FS_KEEP_CANVAS;break;
    case 15:case 18:case 22:want=FS_KEEP_LOSS;break;
    case 16:case 23:want=FS_KEEP_CONFLICT;break;
    case 29:want=FS_KEEP_UNRELATED;break;
    }
    CHECK(end_step(&c,&f)==want);
    return 0;
}
#ifndef ARM_REVIEW
#include <stdio.h>
int main(void) {
    for (int i=0;i<32;i++) {
        int failure=run_case(i);
        if (failure) { fprintf(stderr,"case %d failed at line %d\n",i,failure); return 1; }
    }
    return 0;
}
#endif
