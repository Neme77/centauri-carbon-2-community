// SPDX-License-Identifier: GPL-3.0-or-later
/* Use the upstream fake LVGL and sockets, only run the 4.5-specific cases. */
#define NUI_45 1
#define main unused_legacy_suite
#include "test_nui.c"
#undef main

/* The combined payload also links the Settings view in the host fixture. */
void ui_view_set_set_show(void *a,void *b,void *c,void *d) {
    (void)a; (void)b; (void)c; (void)d;
}

static const char *data45 =
    "{\"available\":true,\"nozzle\":\"1111111111111111\","
    "\"nozzles\":[{\"id\":\"1111111111111111\",\"name\":\"Brass\"},{\"id\":\"2222222222222222\",\"name\":\"Hardened\"}],"
    "\"plates\":[{\"id\":\"aaaaaaaaaaaaaaaa\",\"name\":\"PEI\",\"side\":\"A\",\"measure\":\"cccccccccccccccc\","
    "\"measures\":[{\"id\":\"bbbbbbbbbbbbbbbb\",\"temp\":55,\"nozzle\":\"2222222222222222\"}]}]}";

int main(void) {
    PLATES=data45;
    for (int i=0;i<11;i++) fonts[i].line_height=12+2*i;
    nui_home_show(NULL,NULL,NULL,NULL);
    assert(ticker && !nsockets);
    test_home=card(&screen,0,0,532,300);
    lv_obj_t *decoy=card(test_home,332,79,180,52);
    lv_obj_t *nozzle=card(test_home,332,79,180,52);
    lv_obj_t *plate=card(test_home,332,139,180,52);
    test_cards[0]=nozzle;
    test_cards[1]=plate;
    tick(ticker);
    assert(!ticker && !decoy->ncbs && nozzle->ncbs==1 && plate->ncbs==1);
    nui_home_show(NULL,NULL,NULL,NULL);
    assert(home_shown==2 && !ticker && nozzle->ncbs==1);
    fire(nozzle,LV_EVENT_LONG_PRESSED);
    assert(!top.nkids && !nsockets && !released);
    test_enabled=1;
    fire(nozzle,LV_EVENT_CLICKED);
    assert(!top.nkids && !nsockets);
    fire(nozzle,LV_EVENT_LONG_PRESSED);
    assert(top.nkids==1 && has_text("Hardened") && released==1);
    test_enabled=0;
    fire(find(&top,"Hardened"),LV_EVENT_CLICKED);
    assert(!pop.panel && !posts && nsockets==1);
    test_enabled=1;
    fire(nozzle,LV_EVENT_LONG_PRESSED);
    lv_obj_t *button=find(&top,"Hardened");
    test_age=16;fire(button,LV_EVENT_CLICKED);assert(!posts);
    test_age=0;test_up=0;fire(button,LV_EVENT_CLICKED);assert(!posts);
    test_up=1;printer_status="Printing";fire(button,LV_EVENT_CLICKED);assert(!posts);
    printer_status="Idle";
    post_reply="{\"selected\":true,\"applied\":true}";
    fire(button,LV_EVENT_CLICKED);
    assert(posts==1 && !strcmp(last_body,"2222222222222222\n") && !strcmp(last_post,"/api/plates/nozzle/select"));
    run_timers();
    test_home=card(&screen,0,0,532,300);
    test_cards[0]=card(test_home,88,122,60,54);
    test_cards[1]=card(test_home,154,122,60,54);
    lv_obj_t *other=card(test_home,332,139,180,52);
    nui_home_show(NULL,NULL,NULL,NULL);
    assert(!other->ncbs && test_cards[0]->ncbs==1 && test_cards[1]->ncbs==1);
    fire(plate,LV_EVENT_LONG_PRESSED);
    assert(!pop.panel);
    plate=test_cards[1];
    fire(plate,LV_EVENT_LONG_PRESSED);
    post_code=409;post_reply=MOUNT_NEEDS_RESTART;
    fire(find(&top,"PEI"),LV_EVENT_CLICKED);
    assert(posts==2 && pop.confirm==0 && !strcmp(last_body,"aaaaaaaaaaaaaaaa\nbbbbbbbbbbbbbbbb\n"));
    fire(find(&top,"Cancel"),LV_EVENT_CLICKED);
    assert(posts==2 && pop.confirm<0);
    fire(find(&top,"PEI"),LV_EVENT_CLICKED);
    test_enabled=0;
    fire(find(&top,"Load and restart"),LV_EVENT_CLICKED);
    assert(posts==3 && !pop.panel && !strstr(last_body,"REBOOT"));
    test_enabled=1;fire(plate,LV_EVENT_LONG_PRESSED);
    fire(find(&top,"PEI"),LV_EVENT_CLICKED);
    test_age=45;fire(find(&top,"Load and restart"),LV_EVENT_CLICKED);
    assert(posts==4 && !strstr(last_body,"REBOOT"));
    test_age=0;
    fire(find(&top,"PEI"),LV_EVENT_CLICKED);
    post_code=202;post_reply="{\"mounted\":true,\"reboot\":true}";
    fire(find(&top,"Load and restart"),LV_EVENT_CLICKED);
    assert(posts==6 && !strcmp(last_body,"aaaaaaaaaaaaaaaa\nbbbbbbbbbbbbbbbb\nREBOOT\n") && !strcmp(last_post,"/api/plates/mount"));
    run_timers();
    fire(plate,LV_EVENT_LONG_PRESSED);
    pop.rows[0].measure[1]='\n';
    fire(find(&top,"PEI"),LV_EVENT_CLICKED);
    assert(posts==6 && !conn.open);
    pop_close();
    char err[128];int reboot=0;
    raw_reply="HTTP/1.0 409 X\r\nContent-Length: 1024\r\n\r\n{\"reboot_required\":true}";
    assert(post("/api/plates/mount","test",err,sizeof(err),&reboot)==-1 && !reboot);
    assert(!conn.open && !pop.panel);
    puts("PASS 4.5 opt-in, live button identity, both layouts, idle and stale, restart confirmation, disabled while open, malformed ID and incomplete reply");
    return 0;
}
