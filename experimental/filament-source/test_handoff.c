#include "handoff.h"
static int called(void *ptr) {
    (*(int *)ptr)++;
    return 73;
}
int run_case(int n) {
    struct fs_context c={0},other={0};
    fs_link_event(&c,FS_UP,0);
    int display=n==8||n==9;
    struct fs_handoff h=fs_submit(&c,display?FS_TOUCH_MULTI:FS_API_1020,101);
    if (display) fs_display_ready(&c,h.operation.token,0,FS_CLEARED);
    else fs_slicer_ready(&c,h.operation.token,FS_CLEARED,1);
    if (!display && n!=1) fs_forward(&h,n==2?202:101,n!=3);
    if (n==4) fs_forward(&h,101,1);
    struct fs_execution ex=fs_bind(&c,&h,n==5?202:101,9);
    fs_after_start(&ex,n==6?8:9,0);
    fs_s9_enter(&c,&ex.file,n!=10);
    if (n==9) fs_link_event(&c,FS_DOWN,1);
    int count=0;
    int result=fs_dispatch_cleanup(n==11?&other:&c,&ex,n==7?8:9,n!=12,called,&count);
    fs_s9_leave(&ex.file);
    if (n==0||n==8) return result==0 && !count ? 0:__LINE__;
    return result==73 && count==1 ? 0:__LINE__;
}
#ifndef ARM_REVIEW
int main(void) {
    for (int i=0;i<13;i++) if (run_case(i)) return i+1;
    return 0;
}
#endif
