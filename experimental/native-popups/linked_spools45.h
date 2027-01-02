// SPDX-License-Identifier: GPL-3.0-or-later
/* Opt-in classic Community Settings viewer. No polling, account or slot actions. */
enum { LINKED_SPOOLS = CHAMBER + 1, LINKED_ROWS = 2 };
typedef struct {
    lv_obj_t *card, *swatch, *title, *product, *weight;
} linked_row;
static struct {
    linked_row rows[LINKED_ROWS];
    lv_obj_t *prev, *next, *reload;
    int page, pages;
} linked;

static lv_obj_t *linked_label(lv_obj_t *parent, int x, int y, int width, lv_color_t colour) {
    lv_obj_t *l = label(parent, "", 16, colour);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_size(l, width, 22);
    lv_obj_set_pos(l, x, y);
    return l;
}

static int linked_fill(linked_row *row, jv *item) {
    const char *id = jgets(item, "spoolman_id"), *brand = jgets(item, "brand");
    const char *name = jgets(item, "name"), *material = jgets(item, "material");
    const char *color = jgets(item, "color");
    jv *grams = jget(item, "remaining_g");
    if (!*id || strlen(id) > 15 || strlen(brand) > 96 || strlen(name) > 96 || strlen(material) > 32 ||
        !grams || grams->type != 'n' || !(grams->num >= -1000000 && grams->num <= 25000) ||
        (int)grams->num != grams->num) return 0;
    for (const char *p = id; *p; ++p) if (*p < '0' || *p > '9') return 0;
    if (*color) {
        if (strlen(color) != 7 || *color != '#') return 0;
        for (const char *p = color + 1; *p; ++p)
            if (!((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') || (*p >= 'A' && *p <= 'F'))) return 0;
        lv_obj_set_style_bg_color(row->swatch, C(strtoul(color + 1, NULL, 16)), 0);
        lv_obj_clear_flag(row->swatch, LV_OBJ_FLAG_HIDDEN);
    } else lv_obj_add_flag(row->swatch, LV_OBJ_FLAG_HIDDEN);
    char text[128];
    snprintf(text, sizeof(text), "#%s  %s", id, *brand ? brand : "Unknown brand");
    lv_label_set_text(row->title, text);
    lv_label_set_text(row->product, *name ? name : *material ? material : "Unnamed filament");
    snprintf(text, sizeof(text), "%d g", (int)grams->num);
    lv_label_set_text(row->weight, text);
    return 1;
}

static int linked_render(jv *root, int page) {
    jv *total = jget(root, "total"), *items = jget(root, "spools");
    if (!root || root->type != 'o' || !items || items->type != 'a' || !total || total->type != 'n' ||
        !(total->num >= 0 && total->num <= 128) || (int)total->num != total->num) return 0;
    int count = (int)total->num, n = 0;
    for (jv *it = items->kid; it; it = it->next) {
        if (n == LINKED_ROWS || !linked_fill(&linked.rows[n], it)) return 0;
        ++n;
    }
    int left = count - page * LINKED_ROWS;
    if (n != (left < 0 ? 0 : left > LINKED_ROWS ? LINKED_ROWS : left)) return 0;
    if (!n) {
        status(count ? "List changed. Reload from page 1." : "No linked spools in Control", DIM);
        return 1;
    }
    linked.page = page;
    linked.pages = (count + LINKED_ROWS - 1) / LINKED_ROWS;
    for (int i = 0; i < n; ++i) lv_obj_clear_flag(linked.rows[i].card, LV_OBJ_FLAG_HIDDEN);
    if (page) lv_obj_clear_flag(linked.prev, LV_OBJ_FLAG_HIDDEN);
    if (page + 1 < linked.pages) lv_obj_clear_flag(linked.next, LV_OBJ_FLAG_HIDDEN);
    char text[64];
    snprintf(text, sizeof(text), "Control cache   Page %d / %d", page + 1, linked.pages);
    status(text, DIM);
    return 1;
}

static void linked_load(int page) {
    /* Hide every row until the entire new page has passed validation. */
    for (int i = 0; i < LINKED_ROWS; ++i) lv_obj_add_flag(linked.rows[i].card, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(linked.prev, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(linked.next, LV_OBJ_FLAG_HIDDEN);
    linked.page = linked.pages = 0;
    char path[64];
    snprintf(path, sizeof(path), "/api/spoolman/linked?page=%d", page);
    char *buf = malloc(6144);
    if (!buf) { status("Not enough memory", WARN); return; }
    int code = http("GET", path, NULL, buf, 6144);
    if (code == 200) {
        jp = buf;
        jv *root = jparse(0);
        jws();
        if (*jp || !linked_render(root, page)) status("Invalid spool page", WARN);
        jfree(root);
    } else if (code == 401 || code == 403) status("Control locked. Use the web panel.", WARN);
    else if (code == 409) status("Spoolman disabled in Control", DIM);
    else status("Linked spools unavailable", WARN);
    free(buf);
}

static void linked_click(lv_event_t *e) {
    if (!pop.backdrop || pop.kind != LINKED_SPOOLS) return;
    lv_obj_t *target = lv_event_get_target(e);
    if (target == linked.reload) linked_load(0);
    else if (target == linked.prev && linked.page > 0) linked_load(linked.page - 1);
    else if (target == linked.next && linked.page + 1 < linked.pages) linked_load(linked.page + 1);
}

static lv_obj_t *linked_button(int x, const char *text) {
    lv_obj_t *b = button(pop.panel, 140, 46, 0);
    lv_obj_set_pos(b, x, 209);
    lv_obj_align(label(b, text, 16, TEXT), LV_ALIGN_CENTER, 0, 0);
    lv_obj_add_event_cb(b, linked_click, LV_EVENT_CLICKED, NULL);
    return b;
}

static void linked_open(lv_event_t *e) {
    if (pop.backdrop || !live_home(restart_list(), lv_event_get_target(e), 1)) return;
    pop_shell(LINKED_SPOOLS, "Linked spools", "Reading Control...");
    for (int i = 0; i < LINKED_ROWS; ++i) {
        linked_row *r = &linked.rows[i];
        r->card = lv_obj_create(pop.panel);
        plain(r->card, CARD, 255, 8);
        lv_obj_set_pos(r->card, 18, 68 + 65 * i);
        lv_obj_set_size(r->card, 444, 59);
        r->swatch = lv_obj_create(r->card);
        plain(r->swatch, DIM, 255, 6);
        lv_obj_set_pos(r->swatch, 12, 12);
        lv_obj_set_size(r->swatch, 35, 35);
        r->title = linked_label(r->card, 60, 6, 252, TEXT);
        r->product = linked_label(r->card, 60, 31, 370, DIM);
        r->weight = linked_label(r->card, 318, 6, 120, ACCENT);
    }
    linked.prev = linked_button(18, "Previous");
    linked.reload = linked_button(170, "Reload");
    linked.next = linked_button(322, "Next");
    linked_load(0);
}
