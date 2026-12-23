// SPDX-License-Identifier: GPL-3.0-or-later
#define NUI_45 1
#define main unused_legacy_suite
#include "test_nui.c"
#undef main
void ui_view_set_set_show(void *a,void *b,void *c,void *d){(void)a;(void)b;(void)c;(void)d;}
#define TICKET "abcdef1234567890"
static void begin(int type){
    test_link=type;
    post_code=202;post_reply=TICKET;
    fire(test_chamber,LV_EVENT_LONG_PRESSED);
    assert(!strcmp(last_post,CHAMBER_PATH)&&!strcmp(last_body,"read")&&pop.chamber.poll);
}
static void snapshot(const char *state){
    post_code=200;post_reply=state;
    chamber_poll(pop.chamber.poll);
    assert(!strcmp(last_body,"poll:" TICKET) && !pop.chamber.poll);
}
static void click(const char *item){
    lv_obj_t *b=find(&top,item);assert(b);
    fire(b,LV_EVENT_CLICKED);
}
int main(void){
    for(int i=0;i<11;i++)fonts[i].line_height=12+2*i;
    test_home=card(&screen,0,0,532,300);
    test_cards[0]=card(test_home,332,79,180,52);
    test_cards[1]=card(test_home,332,139,180,52);
    test_chamber=card(test_home,332,199,180,52);
    lv_obj_t *other=card(test_home,332,199,180,52);
    assert(attach()&&attach()&&test_chamber->ncbs==1&&!other->ncbs);
    test_link='P';fire(test_chamber,LV_EVENT_LONG_PRESSED);
    test_link=0;test_enabled=1;fire(test_chamber,LV_EVENT_LONG_PRESSED);
    test_link='D';fire(test_chamber,LV_EVENT_CLICKED);
    assert(!posts&&!released&&!pop.backdrop);
    begin('P');snapshot("P:034:059:60:0:1");
    assert(has_text("Panda Breath")&&has_text("Chamber  34"));
    click("+");click("+");click("Enable Auto");
    assert(has_text("60 C?")&&posts==2);
    click("Close");assert(!pop.backdrop&&posts==2);
    begin('D');snapshot("D:032:040:55:1:1");
    click("-");click("Apply target");
    assert(has_text("40 C?"));
    post_code=202;post_reply=TICKET;
    click("Confirm");assert(!strcmp(last_body,"set:" TICKET ":40"));
    snapshot("D:032:040:55:1:1");
    click("Turn off");post_code=202;post_reply=TICKET;
    click("Confirm");assert(!strcmp(last_body,"set:" TICKET ":00"));
    snapshot("D:032:040:55:0:1");assert(has_text("Auto off"));
    pop_close();
    begin('P');snapshot("P:031:050:60:1:0");
    assert(!has_text("Turn off")&&has_text("Read only"));pop_close();
    begin('D');snapshot("P:031:050:60:1:1");
    assert(!has_text("Apply target")&&has_text("Unavailable"));pop_close();
    begin('P');snapshot("P:031:045:60:1:1");
    click("Turn off");int last=posts;
    test_link=0;click("Confirm");assert(!pop.backdrop&&posts==last);
    begin('P');post_code=202;post_reply="wait";
    for(int i=0;i<13;i++)chamber_poll(pop.chamber.poll);
    assert(!pop.chamber.poll && has_text("Unavailable"));
    pop_close();
    return 0;
}
