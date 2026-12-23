/* Match the live children of home_menu by identity. The semi-original
 * layout has horizontal cards. A coordinate match would select other widgets.
 * Never dereference a cached native pointer unless it is in the active tree. */
static void card_cb(lv_event_t *e) {
    int k = (int)(intptr_t)lv_event_get_user_data(e);
    if (k < 0 || k > 1 || lv_event_get_target(e) != CARD_WIDGET(k) ||
        pop.backdrop || !popups_enabled()) return;
    lv_indev_t *input = lv_indev_get_act();
    if (!input) return;
    lv_indev_wait_release(input);
    pop_open(k);
}
static lv_obj_t *live_home(lv_obj_t *o, lv_obj_t *wanted, int depth) {
    if (!o || !wanted) return NULL;
    if (o == wanted) return o;
    if (!depth) return NULL;
    uint32_t n = lv_obj_get_child_cnt(o);
    for (uint32_t i=0; i<n && i<64; i++) {
        lv_obj_t *v = live_home(lv_obj_get_child(o,(int32_t)i),wanted,depth-1);
        if (v) return v;
    }
    return NULL;
}
#include "restart45.h"
#include "chamber45.h"
static int attach(void) {
    lv_disp_t *disp = lv_disp_get_default();
    if (!disp) return 0;
    lv_obj_t *home = live_home(lv_disp_get_scr_act(disp), HOME_WIDGET, 6);
    if (!home) return 0;
    lv_obj_t *cards[] = { CARD_WIDGET(0), CARD_WIDGET(1) };
    if (!cards[0] || !cards[1] || cards[0] == cards[1]) return 0;
    uint32_t n = lv_obj_get_child_cnt(home), found = 0;
    for (uint32_t i=0;i<n && i<96;++i) {
        lv_obj_t *child = lv_obj_get_child(home,(int32_t)i);
        for (int k=0;k<2;k++) if (child == cards[k]) found |= 1U << k;
    }
    if (found != 3) return 0;
    lv_obj_t *chamber = live_home(home,CHAMBER_WIDGET,1);
    if (chamber && chamber!=home && chamber!=cards[0] && chamber!=cards[1] &&
        !lv_obj_has_flag(chamber,LV_OBJ_FLAG_USER_4)) {
        lv_obj_add_flag(chamber,LV_OBJ_FLAG_USER_4);
        lv_obj_add_event_cb(chamber,chamber_hold,LV_EVENT_LONG_PRESSED,NULL);
    }
    for (int k=0;k<2;k++) {
        lv_obj_t *o = cards[k];
        if (!lv_obj_has_flag(o, LV_OBJ_FLAG_USER_4)) {
            lv_obj_add_flag(o, LV_OBJ_FLAG_USER_4);
            lv_obj_add_event_cb(o, card_cb, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)k);
        }
    }
    return 1;
}
static lv_timer_t *ticker;
static unsigned attempts;
static void tick(lv_timer_t *t) {
    if (t && (attach() || ++attempts >= 5)) {
        ticker = NULL;
        lv_timer_del(t);
    }
}
void nui_home_show(void *a, void *b, void *c, void *d) {
    ui_view_home_home_show(a,b,c,d);
    attempts=0;
    if (attach()) {
        if (ticker) { lv_timer_del(ticker); ticker=NULL; }
    } else if (!ticker) ticker=lv_timer_create(tick, 400, NULL);
}
