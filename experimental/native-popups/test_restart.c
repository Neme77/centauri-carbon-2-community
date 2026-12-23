// SPDX-License-Identifier: GPL-3.0-or-later
#define NUI_45 1
#define main unused_legacy_suite
#include "test_nui.c"
#undef main
static int shown;
void ui_view_set_set_show(void *a,void *b,void *c,void *d) {
    (void)a; (void)b; (void)c; (void)d;
    shown++;
}
#define TOKEN "0123456789abcdef0123456789abcdef"
#define ARM "{\"token\":\"" TOKEN "\",\"expires_in\":30}\n"
int main(void) {
    for(int i=0;i<11;i++) fonts[i].line_height=12+2*i;
    test_settings=card(&screen,60,0,472,300);
    test_list=card(&screen,10,10,450,250);
    nui_settings_show(NULL,NULL,NULL,NULL);
    assert(!test_list->nkids);
    test_list=card(test_settings,11,0,450,250);
    nui_settings_show(NULL,NULL,NULL,NULL);
    nui_settings_show(NULL,NULL,NULL,NULL);
    assert(shown==3 && test_list->nkids==1 && !posts && !test_enabled);
    lv_obj_t *row=find(test_list,"Restart printer");
    post_code=409;
    fire(row,LV_EVENT_CLICKED);
    assert(posts==1 && !strcmp(last_body,"ARM_IDLE_REBOOT") && !strcmp(last_post,RESTART_PATH));
    assert(has_text("unavailable") && !pop.action);
    fire(find(&top,"Close"),LV_EVENT_CLICKED);
    post_code=200; post_reply=ARM "x";
    fire(row,LV_EVENT_CLICKED);
    assert(!pop.action);
    pop_close();
    post_reply=ARM;
    fire(row,LV_EVENT_CLICKED);
    assert(has_text("Confirm restart") && posts==3);
    fire(find(&top,"Close"),LV_EVENT_CLICKED);
    assert(!pop.restart_request[0] && posts==3);
    fire(row,LV_EVENT_CLICKED);
    run_timers();
    assert(!pop.backdrop && posts==4);
    fire(row,LV_EVENT_CLICKED);
    post_code=409;
    fire(pop.action,LV_EVENT_CLICKED);
    assert(posts==6 && has_text("blocked") && !pop.action);
    pop_close();
    post_code=200;
    fire(row,LV_EVENT_CLICKED);
    lv_obj_t *ok=pop.action;
    post_code=202; post_reply="{\"accepted\":true,\"reboot_pending\":true}\n";
    fire(ok,LV_EVENT_CLICKED);
    fire(ok,LV_EVENT_CLICKED);
    assert(posts==8 && !strcmp(last_body,"REBOOT_IDLE:" TOKEN));
    assert(has_text("Restart requested") && !pop.restart_request[0]);
    pop_close();
    return 0;
}
