// SPDX-License-Identifier: GPL-3.0-or-later
#define NUI_LINKED_SPOOLS 1
#define NUI_45 1
#define main unused_legacy_suite
#include "test_nui.c"
#undef main

void ui_view_set_set_show(void *a, void *b, void *c, void *d) {
    (void)a; (void)b; (void)c; (void)d;
}

#define OK "HTTP/1.0 200 OK\r\n\r\n"
#define FIRST "{\"spoolman_id\":\"101\",\"brand\":\"Example\",\"name\":\"Ocean PETG\"," \
              "\"material\":\"PETG\",\"color\":\"#2AA9DC\",\"remaining_g\":457}"
#define SECOND "{\"spoolman_id\":\"102\",\"brand\":\"Sample\",\"name\":\"Apricot PLA\"," \
               "\"material\":\"PLA\",\"color\":\"#F98943\",\"remaining_g\":802}"
#define PAGE_ONE OK "{\"total\":3,\"spools\":[" FIRST "," SECOND "]}"
#define HIDDEN(o) lv_obj_has_flag((o), LV_OBJ_FLAG_HIDDEN)

static void check_empty(const char *message) {
    assert(strstr(status_text(), message));
    assert(HIDDEN(linked.rows[0].card) && HIDDEN(linked.rows[1].card));
    assert(HIDDEN(linked.prev) && HIDDEN(linked.next) && !HIDDEN(linked.reload));
    assert(!posts && !conn.open);
}

static void retry(const char *response, const char *message) {
    raw_reply = response;
    fire(linked.reload, LV_EVENT_CLICKED);
    check_empty(message);
}

int main(void) {
    for (int i = 0; i < 11; i++) fonts[i].line_height = 12 + 2 * i;
    test_settings = card(&screen, 60, 0, 472, 300);
    test_list = card(test_settings, 11, 0, 450, 250);
    nui_settings_show(NULL, NULL, NULL, NULL);
    nui_settings_show(NULL, NULL, NULL, NULL);
    assert(test_list->nkids == 2 && !nconnects);
    assert(find(test_list, "Restart printer"));
    raw_reply = PAGE_ONE;
    fire(find(test_list, "Linked spools"), LV_EVENT_CLICKED);
    assert(nconnects == 1 && !strncmp(conn.req, "GET /api/spoolman/linked?page=0 ", 32));
    assert(!strcmp(status_text(), "Control cache   Page 1 / 2"));
    assert(has_text("#101  Example") && has_text("Ocean PETG") && has_text("457 g"));
    assert(has_text("#102  Sample") && has_text("Apricot PLA") && has_text("802 g"));
    assert(!HIDDEN(linked.rows[0].swatch) && !HIDDEN(linked.rows[1].card));
    assert(HIDDEN(linked.prev) && !HIDDEN(linked.next));

    raw_reply = OK "{\"total\":3,\"spools\":[{\"spoolman_id\":\"103\",\"material\":\"ABS\",\"remaining_g\":0}]}";
    fire(linked.next, LV_EVENT_CLICKED);
    assert(!strncmp(conn.req, "GET /api/spoolman/linked?page=1 ", 32));
    assert(has_text("#103  Unknown brand") && has_text("ABS") && has_text("0 g"));
    assert(HIDDEN(linked.rows[0].swatch) && HIDDEN(linked.rows[1].card));
    assert(!HIDDEN(linked.prev) && HIDDEN(linked.next));
    raw_reply = PAGE_ONE;
    fire(linked.prev, LV_EVENT_CLICKED);
    assert(linked.page == 0 && !HIDDEN(linked.rows[1].card));
    raw_reply = OK "{\"total\":1,\"spools\":[]}";
    fire(linked.next, LV_EVENT_CLICKED);
    check_empty("List changed");

    raw_reply = PAGE_ONE;
    fire(linked.reload, LV_EVENT_CLICKED);
    assert(linked.pages == 2 && !HIDDEN(linked.rows[0].card));
    retry("HTTP/1.0 403 Forbidden\r\n\r\n", "Control locked");
    retry("HTTP/1.0 401 Unauthorized\r\n\r\n", "Control locked");
    retry("HTTP/1.0 409 Conflict\r\n\r\n", "Spoolman disabled");
    retry(OK "{\"total\":0,\"spools\":[]}", "No linked spools");
    retry(OK "{\"total\":2,\"spools\":[" FIRST ",{}]}", "Invalid spool page");
    retry(OK "{\"total\":3,\"spools\":[" FIRST "]}", "Invalid spool page");
    retry(OK "{\"total\":1,\"spools\":[", "Invalid spool page");
    retry(PAGE_ONE "x", "Invalid spool page");
    fail_connect_at = nconnects + 1;
    retry(PAGE_ONE, "unavailable");
    fire(linked.reload, LV_EVENT_CLICKED);
    assert(!HIDDEN(linked.rows[0].card));
    fire(find(&top, "Close"), LV_EVENT_CLICKED);
    assert(!pop.backdrop && !posts && !conn.open);
    puts("PASS: linked spools (Settings, pagination, failures, GET only)");
    return 0;
}
