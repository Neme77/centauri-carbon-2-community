/* SPDX-License-Identifier: GPL-3.0-or-later
 * The native Settings list owns the row. The panel owns the restart policy.
 * No polling, direct reboot, or retry on a lost response. */
void ui_view_set_set_show(void *, void *, void *, void *);
#define RESTART_PATH "/api/recovery/idle-reboot"

static void restart_confirm(lv_event_t *e) {
    if (!pop.backdrop || pop.kind != RESTART || !pop.action ||
        pop.action != lv_event_get_target(e) || !pop.restart_request[0]) return;
    lv_obj_add_flag(pop.action, LV_OBJ_FLAG_HIDDEN);
    pop.action = NULL;
    char reply[1024];
    int code = http("POST", RESTART_PATH, pop.restart_request, reply, sizeof(reply));
    memset(pop.restart_request, 0, sizeof(pop.restart_request));
    if (code == 202 && !strcmp(reply,"{\"accepted\":true,\"reboot_pending\":true}\n")) {
        status("Restart requested. Final checks pending.", ACCENT);
    } else if (code == 409 || code == 403) {
        status("Restart blocked or confirmation expired", WARN);
    } else status("Result unknown. Check the printer.", WARN);
}
static int restart_arm(void) {
    static const char head[] = "{\"token\":\"";
    char reply[1024];
    if (http("POST", RESTART_PATH, "ARM_IDLE_REBOOT", reply, sizeof(reply)) != 200 ||
        strncmp(reply, head, sizeof(head)-1)) return 0;
    char *s = reply + sizeof(head)-1;
    for (int i=0;i<32;i++)
        if (!(s[i]>='0' && s[i]<='9') && !(s[i]>='a' && s[i]<='f')) return 0;
    if (strcmp(s+32,"\",\"expires_in\":30}\n")) return 0;
    s[32]=0;
    return snprintf(pop.restart_request,sizeof(pop.restart_request),"REBOOT_IDLE:%s",s)==44;
}
static lv_obj_t *restart_list(void) {
    lv_disp_t *disp = lv_disp_get_default();
    if (!disp) return NULL;
    lv_obj_t *menu = live_home(lv_disp_get_scr_act(disp), SETTINGS_MENU, 6);
    if (!menu || lv_obj_has_flag(menu, LV_OBJ_FLAG_HIDDEN)) return NULL;
    return live_home(menu, SETTINGS_LIST, 4);
}
#ifdef NUI_LINKED_SPOOLS
#include "linked_spools45.h"
#endif
static void restart_open(lv_event_t *e) {
    if (pop.backdrop || !live_home(restart_list(),lv_event_get_target(e),1)) return;
    pop_shell(RESTART,"Restart printer?", "Checking CC2 Control...");
    if (!restart_arm()) {
        status("Restart unavailable", WARN);
        lv_obj_set_pos(label(pop.panel,"Check CC2 Control and wait until",18,TEXT),22,102);
        lv_obj_set_pos(label(pop.panel,"the printer is idle and cool.",18,TEXT),22,132);
        return;
    }
    pop.close_timer = lv_timer_create(close_later_cb,25000,NULL);
    if (!pop.close_timer) { pop_close(); return; }
    status("Confirm within 25 seconds", DIM);
    lv_obj_set_pos(label(pop.panel,"The whole printer will restart.",20,TEXT),22,94);
    lv_obj_set_pos(label(pop.panel,"Close to cancel.",16,DIM),22,130);
    pop.action = button(pop.panel,210,54,1);
    lv_obj_set_pos(pop.action,248,194);
    lv_obj_align(label(pop.action,"Confirm restart",18,WARN),LV_ALIGN_CENTER,0,0);
    lv_obj_add_event_cb(pop.action,restart_confirm,LV_EVENT_CLICKED,NULL);
}
void nui_settings_show(void *a, void *b, void *c, void *d) {
    ui_view_set_set_show(a,b,c,d);
    lv_obj_t *list=restart_list();
    if (!list || lv_obj_has_flag(list,LV_OBJ_FLAG_USER_4)) return;
    lv_obj_t *row=button(list,410,52,1);
    lv_obj_align(label(row,"Restart printer",18,TEXT),LV_ALIGN_CENTER,0,0);
    lv_obj_add_event_cb(row,restart_open,LV_EVENT_CLICKED,NULL);
#ifdef NUI_LINKED_SPOOLS
    row=button(list,410,52,1);
    lv_obj_align(label(row,"Linked spools",18,TEXT),LV_ALIGN_CENTER,0,0);
    lv_obj_add_event_cb(row,linked_open,LV_EVENT_CLICKED,NULL);
#endif
    lv_obj_add_flag(list,LV_OBJ_FLAG_USER_4);
}
