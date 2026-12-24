/* The Spoolman slot field: each linked spool's Canvas slot written to a Spoolman spool extra field (spoolman.h).
 * A stateful fake Spoolman on loopback keeps each spool's `extra` the way Spoolman does (merged per key, null removes
 * a value, or 422 for null like Spoolman before 0.26) and counts every request, so the tests can say exactly what was
 * written and that nothing else was. */
#define _GNU_SOURCE
#include <stdatomic.h>
#include <stdlib.h>
#include <pthread.h>
#include <errno.h>
#define main cc2_main_original
#include "../src/main.c"
#undef main
#include <assert.h>

static time_t fake_now = 1790000000;
static long long clock_fake(void) { return 1000000; }
static time_t wall_fake(time_t *t) { if (t) *t = fake_now; return fake_now; }
static void sleep_ms(long ms) { struct timespec ts = {ms / 1000, (ms % 1000) * 1000000L}; nanosleep(&ts, NULL); }

/* ---- the fake Spoolman --------------------------------------------------------------------------------------- */

#define FK_MAX 32
typedef struct {
    long long id;
    int weightless;      /* weightless: no weight at all, so the sync never imports it (it stays unlinked) */
    char slot[160];          /* the stored value of the slot key, as Spoolman keeps it (JSON text, e.g. "Canvas 1" in quotes); "" = none */
    char shelf[64];          /* another extra field, which must never change */
    char slot2[160];         /* the stored value of fk.key2 (an earlier key), "" = none */
} fk_spool;

/* The field definitions, when a test lets the fake keep them (fk.reg_on): Spoolman's own rules for POST
 * /api/v1/field/spool/{key} (the type and multi choice never change, choices are only added). */
#define FK_FIELDS 6
typedef struct { char key[80], name[80], type[16]; int multi, order, n; char choices[16][64]; char def[64]; } fk_field;

static struct {
    pthread_mutex_t mu;
    atomic_int stop, bound, port;
    fk_spool sp[FK_MAX];
    int n;
    char key[80];            /* the slot field's key in this Spoolman */
    const char *fields;      /* the reply to GET /api/v1/field/spool */
    const char *choices;     /* the choices the field accepts, "|a|b|" */
    int patch_status;        /* answer every PATCH with this status, applying nothing */
    int patch_ignore;        /* answer 200 but apply nothing */
    int old_no_null;         /* Spoolman before 0.26: null is not a value (422) */
    atomic_int list_delay_ms;
    int no_extra;            /* spools come without an `extra` object */
    int patches, field_gets, lists, gets, other;
    int patch_multi;         /* a PATCH carried more than the slot key, or something besides `extra` */
    char last_patch[512];
    char last_path[512];
    char key2[80];           /* an earlier slot key the spools may still carry ("" = none) */
    int reg_on;              /* the fake keeps the field definitions below and answers from them */
    fk_field reg[FK_FIELDS];
    int reg_n, field_posts, field_post_status;
    char last_field_post[4096];
} fk = {.mu = PTHREAD_MUTEX_INITIALIZER};

#define FK_FIELDS_OK "[{\"name\":\"Shelf\",\"key\":\"shelf\",\"entity_type\":\"spool\",\"field_type\":\"text\",\"order\":0}," \
    "{\"name\":\"CC2 slot\",\"key\":\"cc2_slot\",\"entity_type\":\"spool\",\"field_type\":\"choice\",\"order\":1," \
    "\"choices\":[\"CC2 Canvas 1\",\"CC2 Canvas 2\",\"CC2 Canvas 3\",\"CC2 Canvas 4\",\"CC2 External\",\"Dryer\"],\"multi_choice\":false}]"
#define FK_CHOICES_OK "|CC2 Canvas 1|CC2 Canvas 2|CC2 Canvas 3|CC2 Canvas 4|CC2 External|Dryer|"

static void fk_send(int fd, const char *data, size_t length) {
    for (size_t at = 0; at < length;) {
        ssize_t sent = send(fd, data + at, length - at, MSG_NOSIGNAL);
        if (sent <= 0) return;
        at += (size_t)sent;
    }
}

static void fk_reply(int fd, int status, const char *body, int total) {
    char head[256];
    int h = total >= 0
        ? snprintf(head, sizeof(head), "HTTP/1.1 %d X\r\nContent-Type: application/json\r\nx-total-count: %d\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n", status, total, strlen(body))
        : snprintf(head, sizeof(head), "HTTP/1.1 %d X\r\nContent-Type: application/json\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n", status, strlen(body));
    fk_send(fd, head, (size_t)h);
    fk_send(fd, body, strlen(body));
}

/* A JSON string of `text`: quotes and backslashes escaped. */
static size_t fk_quote(char *out, size_t cap, const char *text) {
    size_t o = 0;
    out[o++] = '"';
    for (const char *c = text; *c && o + 3 < cap; ++c) { if (*c == '"' || *c == '\\') out[o++] = '\\'; out[o++] = *c; }
    out[o++] = '"'; out[o] = 0;
    return o;
}

static int fk_spool_json(char *out, size_t cap, const fk_spool *s) {
    char extra[512] = "", q[400];
    size_t used = 0;
    if (s->slot[0]) { fk_quote(q, sizeof(q), s->slot); used += (size_t)snprintf(extra + used, sizeof(extra) - used, "\"%s\":%s", fk.key, q); }
    if (s->shelf[0]) { fk_quote(q, sizeof(q), s->shelf); used += (size_t)snprintf(extra + used, sizeof(extra) - used, "%s\"shelf\":%s", used ? "," : "", q); }
    if (s->slot2[0] && fk.key2[0]) { fk_quote(q, sizeof(q), s->slot2); used += (size_t)snprintf(extra + used, sizeof(extra) - used, "%s\"%s\":%s", used ? "," : "", fk.key2, q); }
    char extra_member[600] = "";
    if (!fk.no_extra) snprintf(extra_member, sizeof(extra_member), ",\"extra\":{%s}", extra);
    /* The filament's own `extra` carries the same key with another value: only the spool's own field counts. */
    if (s->weightless)
        return snprintf(out, cap, "{\"id\":%lld,\"used_weight\":0,\"archived\":false,\"filament\":{\"material\":\"PLA\",\"name\":\"Loose %lld\","
                        "\"color_hex\":\"112233\",\"extra\":{\"%s\":\"\\\"CC2 Canvas 4\\\"\"}}%s}", s->id, s->id, fk.key, extra_member);
    return snprintf(out, cap, "{\"id\":%lld,\"remaining_weight\":500,\"used_weight\":10,\"initial_weight\":510,\"archived\":false,"
                    "\"filament\":{\"material\":\"PLA\",\"name\":\"Spool %lld\",\"color_hex\":\"112233\",\"weight\":1000,"
                    "\"extra\":{\"%s\":\"\\\"CC2 Canvas 4\\\"\"}}%s}", s->id, s->id, fk.key, extra_member);
}

static fk_spool *fk_find(long long id) {
    for (int i = 0; i < fk.n; ++i) if (fk.sp[i].id == id) return &fk.sp[i];
    return NULL;
}

/* PATCH /api/v1/spool/{id}: Spoolman's own rules for `extra` (per key, null removes, unknown key and choice refused). */
static void fk_patch(int fd, fk_spool *s, const char *body) {
    fk.patches++;
    snprintf(fk.last_patch, sizeof(fk.last_patch), "%s", body);
    if (fk.patch_status) { fk_reply(fd, fk.patch_status, "{\"message\":\"no\"}", -1); return; }
    const char *end = body + strlen(body), *root = json_skip_space(body, end), *xe;
    const char *root_end = root < end && *root == '{' ? json_container_end(root, end) : NULL;
    const char *extra = root_end ? json_member_object(root, root_end, "extra", '{', &xe) : NULL;
    if (!extra) { fk_reply(fd, 422, "{\"detail\":\"bad body\"}", -1); return; }
    if (json_member(root, root_end, "location") || json_member(root, root_end, "comment")) fk.patch_multi = 1;
    int members = 0;
    for (const char *p = json_skip_space(extra + 1, xe); p < xe && *p == '"';) {
        const char *key_end = json_string_end(p, xe);
        assert(key_end);
        char key[96]; size_t kn = (size_t)(key_end - p - 2); assert(kn < sizeof(key)); memcpy(key, p + 1, kn); key[kn] = 0;
        const char *value = json_skip_space(key_end, xe);
        assert(*value == ':'); value = json_skip_space(value + 1, xe);
        const char *value_end;
        int second = fk.key2[0] && !strcmp(key, fk.key2);
        if (++members > 1 || (strcmp(key, fk.key) && !second)) fk.patch_multi = 1;
        if (strcmp(key, fk.key) && !second && strcmp(key, "shelf")) { fk_reply(fd, 400, "{\"message\":\"Unknown extra field\"}", -1); return; }
        const fk_field *def = NULL;
        for (int i = 0; fk.reg_on && i < fk.reg_n; ++i) if (!strcmp(fk.reg[i].key, key)) def = &fk.reg[i];
        if (fk.reg_on && !def) { fk_reply(fd, 400, "{\"message\":\"Unknown extra field\"}", -1); return; }
        char *target = second ? s->slot2 : s->slot;
        if (!strncmp(value, "null", 4)) {
            if (fk.old_no_null) { fk_reply(fd, 422, "{\"detail\":\"none is not an allowed value\"}", -1); return; }
            if (!fk.patch_ignore) target[0] = 0;
            value_end = value + 4;
        } else {
            assert(*value == '"');
            value_end = json_string_end(value, xe);
            char stored[160];
            assert(spoolman_unescape(value + 1, (int)(value_end - value - 2), stored, sizeof(stored)));
            char choice[170];
            size_t sn = strlen(stored);
            assert(sn >= 2 && stored[0] == '"' && stored[sn - 1] == '"');
            snprintf(choice, sizeof(choice), "|%.*s|", (int)(sn - 2), stored + 1);
            int allowed = 0;
            if (def) for (int i = 0; i < def->n; ++i) { char c[80]; snprintf(c, sizeof(c), "|%s|", def->choices[i]); allowed |= !strcmp(c, choice); }
            else allowed = strstr(fk.choices, choice) != NULL;
            if (!allowed) { fk_reply(fd, 400, "{\"message\":\"Value is not a valid choice.\"}", -1); return; }
            if (!fk.patch_ignore) snprintf(target, 160, "%s", stored);
        }
        const char *p2 = json_skip_space(value_end, xe);
        p = p2 < xe && *p2 == ',' ? json_skip_space(p2 + 1, xe) : p2;
    }
    char out[2048];
    fk_spool_json(out, sizeof(out), s);
    fk_reply(fd, 200, out, -1);
}

static size_t fk_fields_json(char *out, size_t cap) {
    size_t at = (size_t)snprintf(out, cap, "[");
    for (int i = 0; i < fk.reg_n; ++i) {
        const fk_field *f = &fk.reg[i];
        at += (size_t)snprintf(out + at, cap - at, "%s{\"name\":\"%s\",\"key\":\"%s\",\"entity_type\":\"spool\",\"field_type\":\"%s\",\"order\":%d",
                               i ? "," : "", f->name, f->key, f->type, f->order);
        if (f->def[0]) at += (size_t)snprintf(out + at, cap - at, ",\"default_value\":\"%s\"", f->def);
        if (!strcmp(f->type, "choice")) {
            at += (size_t)snprintf(out + at, cap - at, ",\"choices\":[");
            for (int c = 0; c < f->n; ++c) at += (size_t)snprintf(out + at, cap - at, "%s\"%s\"", c ? "," : "", f->choices[c]);
            at += (size_t)snprintf(out + at, cap - at, "],\"multi_choice\":%s", f->multi ? "true" : "false");
        }
        at += (size_t)snprintf(out + at, cap - at, "}");
    }
    at += (size_t)snprintf(out + at, cap - at, "]");
    return at;
}
static fk_field *fk_reg_add(const char *key, const char *name, const char *type, int multi, const char *choices_bar) {
    fk_field *f = &fk.reg[fk.reg_n++];
    memset(f, 0, sizeof(*f));
    snprintf(f->key, sizeof(f->key), "%s", key); snprintf(f->name, sizeof(f->name), "%s", name);
    snprintf(f->type, sizeof(f->type), "%s", type); f->multi = multi; f->order = fk.reg_n;
    for (const char *c = choices_bar; c && *c;) {
        const char *bar = strchr(c, '|'); size_t n = bar ? (size_t)(bar - c) : strlen(c);
        if (n) { memcpy(f->choices[f->n], c, n); f->choices[f->n++][n] = 0; }
        c = bar ? bar + 1 : c + n;
    }
    return f;
}
/* POST /api/v1/field/spool/{key}: add the field, or update it as Spoolman does. */
static void fk_field_post(int fd, const char *key, const char *body) {
    fk.field_posts++;
    snprintf(fk.last_field_post, sizeof(fk.last_field_post), "%s", body);
    if (fk.field_post_status) { fk_reply(fd, fk.field_post_status, "{\"message\":\"no\"}", -1); return; }
    const char *end = body + strlen(body), *root = json_skip_space(body, end), *re = json_container_end(root, end);
    assert(re);
    fk_field nf; memset(&nf, 0, sizeof(nf));
    const char *t; int n;
    assert(json_member_raw_string(root, re, "name", &t, &n) && n > 0 && n < 80); memcpy(nf.name, t, (size_t)n);
    assert(json_member_raw_string(root, re, "field_type", &t, &n) && n < 16); memcpy(nf.type, t, (size_t)n);
    if (json_member_raw_string(root, re, "default_value", &t, &n) && n < 64) memcpy(nf.def, t, (size_t)n);
    (void)spools_bool_member(root, re, "multi_choice", &nf.multi);
    int order = 0; if (json_member_int(root, re, "order", &order)) nf.order = order;
    const char *ce, *ch = json_member_object(root, re, "choices", '[', &ce);
    for (const char *c = ch ? json_skip_space(ch + 1, ce) : NULL; c && c < ce && *c == '"';) {
        const char *c_end = json_string_end(c, ce);
        snprintf(nf.choices[nf.n++], 64, "%.*s", (int)(c_end - c - 2), c + 1);
        c = json_skip_space(c_end, ce); if (c < ce && *c == ',') c = json_skip_space(c + 1, ce);
    }
    snprintf(nf.key, sizeof(nf.key), "%s", key);
    fk_field *old = NULL;
    for (int i = 0; i < fk.reg_n; ++i) if (!strcmp(fk.reg[i].key, key)) old = &fk.reg[i];
    if (old) {
        if (strcmp(old->type, nf.type)) { fk_reply(fd, 400, "{\"message\":\"Field type cannot be changed.\"}", -1); return; }
        if (old->multi != nf.multi) { fk_reply(fd, 400, "{\"message\":\"Multi choice cannot be changed.\"}", -1); return; }
        for (int i = 0; i < old->n; ++i) {
            int kept = 0;
            for (int j = 0; j < nf.n; ++j) kept |= !strcmp(old->choices[i], nf.choices[j]);
            if (!kept) { fk_reply(fd, 400, "{\"message\":\"Cannot remove existing choices.\"}", -1); return; }
        }
        *old = nf;
    } else fk.reg[fk.reg_n++] = nf;
    static char out[8192];
    fk_fields_json(out, sizeof(out));
    fk_reply(fd, 200, out, -1);
}

static void fk_list(int fd, const char *req) {
    int limit = fk.n, offset = 0;
    const char *q = strstr(req, "limit="); if (q) limit = atoi(q + 6);
    q = strstr(req, "offset="); if (q) offset = atoi(q + 7);
    if (offset > fk.n) offset = fk.n;
    int last = offset + limit > fk.n ? fk.n : offset + limit;
    static char body[65536];
    size_t at = 0;
    body[at++] = '[';
    for (int i = offset; i < last; ++i) {
        if (i > offset) body[at++] = ',';
        at += (size_t)fk_spool_json(body + at, sizeof(body) - at, &fk.sp[i]);
    }
    body[at++] = ']'; body[at] = 0;
    fk_reply(fd, 200, body, fk.n);
}

static void *fk_server(void *unused) {
    (void)unused;
    int server = socket(AF_INET, SOCK_STREAM, 0);
    int yes = 1; setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    struct sockaddr_in a; memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    assert(!bind(server, (struct sockaddr *)&a, sizeof(a)));
    socklen_t alen = sizeof(a); assert(!getsockname(server, (struct sockaddr *)&a, &alen));
    fk.port = ntohs(a.sin_port);
    assert(!listen(server, 8));
    fk.bound = 1;
    while (!fk.stop) {
        struct pollfd pfd = {server, POLLIN, 0};
        if (poll(&pfd, 1, 20) <= 0) continue;
        int fd = accept(server, NULL, NULL);
        if (fd < 0) continue;
        static char req[8192]; size_t used = 0; ssize_t n;
        memset(req, 0, sizeof(req));
        struct timeval tv = {5, 0}; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        while ((n = recv(fd, req + used, sizeof(req) - 1 - used, 0)) > 0) {
            used += (size_t)n;
            char *split = strstr(req, "\r\n\r\n");
            if (!split) continue;
            const char *cl = strcasestr(req, "Content-Length:");
            long want = cl ? atol(cl + 15) : 0;
            if (used >= (size_t)(split - req) + 4 + (size_t)want) break;
        }
        const char *body = strstr(req, "\r\n\r\n"); body = body ? body + 4 : "";
        const char *line_end = strstr(req, " HTTP/1.1");
        pthread_mutex_lock(&fk.mu);
        if (line_end) snprintf(fk.last_path, sizeof(fk.last_path), "%.*s", (int)(line_end - req), req);
        const char *api = strstr(req, "/api/v1/");
        if (!strncmp(req, "GET ", 4) && api && !strncmp(api, "/api/v1/field/spool", 19)) {
            fk.field_gets++;
            if (fk.reg_on) { static char out[8192]; fk_fields_json(out, sizeof(out)); fk_reply(fd, 200, out, -1); }
            else fk_reply(fd, 200, fk.fields, -1);
        } else if (!strncmp(req, "POST ", 5) && api && !strncmp(api, "/api/v1/field/spool/", 20)) {
            char key[80]; size_t kn = strcspn(api + 20, " ?"); if (kn > 79) kn = 79;
            memcpy(key, api + 20, kn); key[kn] = 0;
            fk_field_post(fd, key, body);
        } else if (!strncmp(req, "GET ", 4) && api && (!strncmp(api, "/api/v1/spool?", 14) || !strncmp(api, "/api/v1/spool ", 14))) {
            fk.lists++;
            int delay = fk.list_delay_ms;
            pthread_mutex_unlock(&fk.mu);
            if (delay) sleep_ms(delay);
            pthread_mutex_lock(&fk.mu);
            fk_list(fd, req);
        } else if (api && !strncmp(api, "/api/v1/spool/", 14)) {
            fk_spool *s = fk_find(atoll(api + 14));
            if (!s) fk_reply(fd, 404, "{\"message\":\"not found\"}", -1);
            else if (!strncmp(req, "PATCH ", 6)) fk_patch(fd, s, body);
            else if (!strncmp(req, "GET ", 4)) { fk.gets++; char out[2048]; fk_spool_json(out, sizeof(out), s); fk_reply(fd, 200, out, -1); }
            else { fk.other++; fk_reply(fd, 405, "{}", -1); }
        } else { fk.other++; fk_reply(fd, 404, "{}", -1); }
        pthread_mutex_unlock(&fk.mu);
        close(fd);
    }
    close(server);
    return NULL;
}

static pthread_t fk_thread;
static void fk_start(void) {
    pthread_mutex_lock(&fk.mu);
    memset(fk.sp, 0, sizeof(fk.sp)); fk.n = 0;
    snprintf(fk.key, sizeof(fk.key), "cc2_slot");
    fk.fields = FK_FIELDS_OK; fk.choices = FK_CHOICES_OK;
    fk.patch_status = fk.patch_ignore = fk.old_no_null = fk.no_extra = 0;
    fk.patches = fk.field_gets = fk.lists = fk.gets = fk.other = fk.patch_multi = 0;
    fk.last_patch[0] = fk.last_path[0] = 0;
    fk.key2[0] = 0; fk.reg_on = fk.reg_n = fk.field_posts = fk.field_post_status = 0; fk.last_field_post[0] = 0;
    pthread_mutex_unlock(&fk.mu);
    fk.list_delay_ms = 0;
    fk.stop = 0; fk.bound = 0;
    assert(!pthread_create(&fk_thread, NULL, fk_server, NULL));
    for (int i = 0; i < 400 && !fk.bound; ++i) sleep_ms(5);
    assert(fk.bound);
}
static void fk_finish(void) { fk.stop = 1; pthread_join(fk_thread, NULL); }
static fk_spool *fk_add(long long id, const char *slot, const char *shelf) {
    pthread_mutex_lock(&fk.mu);
    fk_spool *s = &fk.sp[fk.n++];
    memset(s, 0, sizeof(*s));
    s->id = id;
    snprintf(s->slot, sizeof(s->slot), "%s", slot);
    snprintf(s->shelf, sizeof(s->shelf), "%s", shelf);
    pthread_mutex_unlock(&fk.mu);
    return s;
}
/* Read under the lock: the server thread may still be closing the last connection. */
static int fk_count(int *what) { pthread_mutex_lock(&fk.mu); int v = *what; pthread_mutex_unlock(&fk.mu); return v; }
static int fk_slot_is(long long id, const char *stored) {
    pthread_mutex_lock(&fk.mu);
    fk_spool *s = fk_find(id);
    int same = s && !strcmp(s->slot, stored);
    pthread_mutex_unlock(&fk.mu);
    return same;
}
static void fk_zero_counts(void) {
    pthread_mutex_lock(&fk.mu);
    fk.patches = fk.field_gets = fk.lists = fk.gets = fk.other = 0;
    pthread_mutex_unlock(&fk.mu);
}

/* ---- the printer side ---------------------------------------------------------------------------------------- */

static long long virtual_now;
static int worker_running(void) {
    pthread_mutex_lock(&spoolman_outbox_mutex);
    int running = spoolman_worker_running;
    pthread_mutex_unlock(&spoolman_outbox_mutex);
    return running;
}
static void wait_worker(void) {
    for (int i = 0; i < 4000 && worker_running(); ++i) sleep_ms(5);
    assert(!worker_running());
}
static void cycle(void) {
    virtual_now += SPOOLMAN_TICK_MS;
    spoolman_tick(virtual_now);
    wait_worker();
    spoolman_tick(virtual_now + 1);
}

static char path_buf[64];
static void setup_printer(void) {
    snprintf(path_buf, sizeof(path_buf), "spoolman-slot-test-%ld.json", (long)getpid());
    spools_path = path_buf; unlink(path_buf);
    memset(&spools, 0, sizeof(spools));
    spools.job.last_tray = -1;
    spools_available = 1;
    spools.enabled = 1;                 /* spool tracking on: the printer follows the trays */
    spools.spoolman_enabled = 1;
    spools.spoolman_slot_sync = 1;
    spoolman_epoch++;
    spoolman_last_tick_ms = 0; virtual_now = 0;
    snprintf(spools.spoolman_url, sizeof(spools.spoolman_url), "http://127.0.0.1:%d", fk.port);
}
static spool_entry *add_linked(const char *id, const char *spoolman_id) {
    spool_entry *sp = &spools.spools[spools.count++];
    memset(sp, 0, sizeof(*sp));
    snprintf(sp->id, sizeof(sp->id), "%s", id);
    snprintf(sp->material, sizeof(sp->material), "PLA");
    snprintf(sp->color, sizeof(sp->color), "#112233");
    snprintf(sp->name, sizeof(sp->name), "Spool %s", spoolman_id);
    sp->diameter = 1.75; sp->density = 1.24; sp->remaining = 500; sp->net = 1000;
    snprintf(sp->spoolman_id, sizeof(sp->spoolman_id), "%s", spoolman_id);
    sp->spoolman_base = -1;
    return sp;
}
static void put_in(int slot, spool_entry *sp) { spool_copy_id(spools.slots[slot].spool, sp->id); }
static void teardown(void) { unlink(spools_path); }

static char response[8192];
static int call(void (*handler)(int, const char *, size_t), const char *body) {
    int pair[2]; assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    handler(pair[0], body, strlen(body));
    close(pair[0]);
    size_t used = 0; ssize_t n;
    while ((n = recv(pair[1], response + used, sizeof(response) - 1 - used, 0)) > 0) used += (size_t)n;
    response[used] = 0; close(pair[1]);
    return atoi(strchr(response, ' ') + 1);
}
static mqtt_client no_printer;
static void spools_get_handler(int fd, const char *body, size_t length) { (void)body; (void)length; spools_get_response(fd, &no_printer); }
static void status_handler(int fd, const char *body, size_t length) { (void)body; (void)length; spoolman_status_response(fd); }
static const char *status_json(void) { assert(call(status_handler, "") == 200); return strstr(response, "\r\n\r\n") + 4; }
static int slot_result_is(const char *result) {
    char want[64]; snprintf(want, sizeof(want), "\"result\":\"%s\"", result);
    const char *slot = strstr(status_json(), "\"slot\":{");
    return slot && strstr(slot, want) != NULL;
}

/* ---- tests ---------------------------------------------------------------------------------------------------- */

static void test_value_mapping(void) {
    spoolman_slot_label_set labels;
    spoolman_slot_labels_for("CC2", labels);
    assert(!strcmp(labels[0], "CC2 Canvas 1") && !strcmp(labels[3], "CC2 Canvas 4") && !strcmp(labels[SPOOL_EXTERNAL], "CC2 External"));
    assert(spoolman_slot_label_in(labels, "CC2 Canvas 2") == 1 && spoolman_slot_label_in(labels, "CC2 External") == 4);
    assert(spoolman_slot_label_in(labels, "Canvas 2") < 0 && spoolman_slot_label_in(labels, "cc2 canvas 2") < 0 &&
           spoolman_slot_label_in(labels, "") < 0 && spoolman_slot_label_in(labels, "Dryer") < 0);
    spoolman_slot_labels_for("Farm-07 left.b", labels);
    assert(!strcmp(labels[1], "Farm-07 left.b Canvas 2") && !strcmp(labels[4], "Farm-07 left.b External"));
    char longest[PRINTER_NAME_MAX + 1]; memset(longest, 'n', PRINTER_NAME_MAX); longest[PRINTER_NAME_MAX] = 0;
    spoolman_slot_labels_for(longest, labels);
    assert(strlen(labels[4]) == PRINTER_NAME_MAX + 9 && strlen(labels[0]) == PRINTER_NAME_MAX + 9);   /* nothing cut */
    /* The printer name: what a Spoolman choice, a JSON string and HTML take as they are. */
    assert(printer_name_valid("CC2", 3) && printer_name_valid("Farm 07 left", 12) && printer_name_valid("a.b-c_d", 7) &&
           printer_name_valid(longest, PRINTER_NAME_MAX));
    assert(!printer_name_valid("", 0) && !printer_name_valid(" CC2", 4) && !printer_name_valid("CC2 ", 4) &&
           !printer_name_valid("a  b", 4) && !printer_name_valid("a\"b", 3) && !printer_name_valid("a\\b", 3) &&
           !printer_name_valid("a<b", 3) && !printer_name_valid("\xd0\x9f", 2) && !printer_name_valid("a/b", 3) &&
           !printer_name_valid(longest, PRINTER_NAME_MAX + 1));
    spoolman_spool e;
    spoolman_slot_parse_key = "cc2_slot";
    static const struct { const char *json; int read, other; const char *slot; } cases[] = {
        {"{\"id\":1,\"extra\":{\"cc2_slot\":\"\\\"CC2 Canvas 1\\\"\"}}", 1, 0, "CC2 Canvas 1"},
        {"{\"id\":1,\"extra\":{\"shelf\":\"\\\"A\\\"\",\"cc2_slot\":\"\\\"CC2 External\\\"\"}}", 1, 0, "CC2 External"},
        {"{\"id\":1,\"extra\":{\"cc2_slot\":\"\\\"CC2 \\\\u0043anvas 2\\\"\"}}", 1, 0, "CC2 Canvas 2"},  /* \\u0043 is C */
        {"{\"id\":1,\"extra\":{\"cc2_slot\":null}}", 1, 0, ""},
        {"{\"id\":1,\"extra\":{}}", 1, 0, ""},
        {"{\"id\":1,\"extra\":{\"cc2_slot\":\"5\"}}", 1, 1, ""},                              /* not a string value */
        {"{\"id\":1,\"extra\":{\"cc2_slot\":\"[\\\"CC2 Canvas 1\\\"]\"}}", 1, 1, ""},               /* a multi choice list */
        {"{\"id\":1,\"extra\":{\"cc2_slot\":\"\\\"CC2 Canvas 1\\\" junk\"}}", 1, 1, ""},
        {"{\"id\":1,\"extra\":{\"cc2_slot\":\"\\\"a very long choice that is not one of ours at all, longer than any label\\\"\"}}", 1, 1, ""},
        {"{\"id\":1,\"filament\":{\"extra\":{\"cc2_slot\":\"\\\"CC2 Canvas 3\\\"\"}}}", 0, 0, ""},  /* only the spool's own extra */
        {"{\"id\":1,\"extra\":{\"cc2_slot_old\":\"\\\"CC2 Canvas 3\\\"\"}}", 1, 0, ""},            /* another key */
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        assert(spoolman_parse_one(cases[i].json, &e));
        assert(e.slot_read == cases[i].read && e.slot_other == cases[i].other && !strcmp(e.slot, cases[i].slot));
    }
    spoolman_slot_parse_key = NULL;
    assert(spoolman_parse_one(cases[0].json, &e) && !e.slot_read && !e.slot[0]);   /* not read unless the sync writes it */
    assert(spoolman_slot_key_ok("cc2_slot") && spoolman_slot_key_ok("a") && spoolman_slot_key_ok("printer_2_slot"));
    assert(!spoolman_slot_key_ok("") && !spoolman_slot_key_ok("CC2") && !spoolman_slot_key_ok("cc2-slot") &&
           !spoolman_slot_key_ok("a b") && !spoolman_slot_key_ok("cc2\"x"));
    char long_key[80]; memset(long_key, 'k', 65); long_key[65] = 0;
    assert(!spoolman_slot_key_ok(long_key)); long_key[64] = 0; assert(spoolman_slot_key_ok(long_key));
    puts("PASS: labels are the printer name and the place (CC2 Canvas 1..4, CC2 External); names are checked; the stored JSON value is decoded, anything else is not ours");
}

static void test_set_move_replace_and_clear(void) {
    fk_start();
    fk_add(1, "", "\"A1\""); fk_add(2, "", "\"B2\""); fk_add(3, "\"CC2 Canvas 3\"", "\"C3\""); fk_add(4, "\"Dryer\"", "");
    setup_printer();
    spool_entry *a = add_linked("aaaaaaaaaaaaaaa1", "1");
    spool_entry *b = add_linked("aaaaaaaaaaaaaaa2", "2");
    spool_entry *c = add_linked("aaaaaaaaaaaaaaa3", "3");
    add_linked("aaaaaaaaaaaaaaa4", "4");
    put_in(0, a); put_in(SPOOL_EXTERNAL, b);
    cycle();
    /* 1 and 2 are set, 3 (not in a slot) loses its label, 4 keeps the choice the user made. */
    assert(fk_slot_is(1, "\"CC2 Canvas 1\"") && fk_slot_is(2, "\"CC2 External\"") && fk_slot_is(3, "") && fk_slot_is(4, "\"Dryer\""));
    assert(fk_count(&fk.patches) == 3 && fk_count(&fk.field_gets) == 1 && !fk.patch_multi);
    pthread_mutex_lock(&fk.mu);
    for (int i = 0; i < 3; ++i) assert(!strcmp(fk.sp[i].shelf, i == 0 ? "\"A1\"" : i == 1 ? "\"B2\"" : "\"C3\""));
    pthread_mutex_unlock(&fk.mu);
    assert(slot_result_is("ok") && strstr(response, "\"written\":2,\"cleared\":1,\"pending\":0"));
    assert(!strcmp(spools.spools[0].spoolman_id, "1") && spools.count == 4);   /* the sync itself is unchanged */

    /* Nothing differs: nothing is written, not even the field is asked for. */
    fk_zero_counts();
    cycle();
    assert(fk_count(&fk.patches) == 0 && fk_count(&fk.field_gets) == 0);
    assert(slot_result_is("ok") && strstr(response, "\"written\":0,\"cleared\":0,\"pending\":0"));

    /* Moved to another tray: the new label, once. */
    spools_bind(2, a);
    fk_zero_counts(); cycle();
    assert(fk_slot_is(1, "\"CC2 Canvas 3\"") && fk_count(&fk.patches) == 1);
    /* Replaced: c goes into tray 3, so a leaves it. */
    spools_bind(2, c);
    fk_zero_counts(); cycle();
    assert(fk_slot_is(1, "") && fk_slot_is(3, "\"CC2 Canvas 3\"") && fk_count(&fk.patches) == 2);
    /* Unassigned: removed from the tray, the label goes. */
    spools_release(2, 1, "changed");
    fk_zero_counts(); cycle();
    assert(fk_slot_is(3, "") && fk_count(&fk.patches) == 1);
    /* The user picks a choice of their own for a spool in a tray: the printer says where it is. */
    pthread_mutex_lock(&fk.mu); snprintf(fk_find(2)->slot, sizeof(fk_find(2)->slot), "\"Dryer\""); pthread_mutex_unlock(&fk.mu);
    fk_zero_counts(); cycle();
    assert(fk_slot_is(2, "\"CC2 External\"") && fk_slot_is(4, "\"Dryer\"") && fk_count(&fk.patches) == 1);
    fk_finish(); teardown();
    puts("PASS: a spool in a slot gets its label, one that leaves (moved, replaced, unassigned) loses it; only what differs is written, other extra fields and other choices stay");
}

static void test_body_holds_only_the_slot_key(void) {
    fk_start();
    fk_add(1, "", "\"A1\"");
    setup_printer();
    put_in(1, add_linked("aaaaaaaaaaaaaaa1", "1"));
    cycle();
    pthread_mutex_lock(&fk.mu);
    assert(!strcmp(fk.last_patch, "{\"extra\":{\"cc2_slot\":\"\\\"CC2 Canvas 2\\\"\"}}"));
    assert(!strncmp(fk.last_path, "PATCH /api/v1/spool/1", 21));
    pthread_mutex_unlock(&fk.mu);
    spools.slots[1].spool[0] = 0;
    cycle();
    pthread_mutex_lock(&fk.mu);
    assert(!strcmp(fk.last_patch, "{\"extra\":{\"cc2_slot\":null}}") && !strcmp(fk.sp[0].shelf, "\"A1\""));
    pthread_mutex_unlock(&fk.mu);
    fk_finish(); teardown();
    puts("PASS: a write carries only the slot key (a JSON-encoded choice, or null to remove it), so the spool's other extra fields are never sent");
}

static void test_unlinked_spools_lose_a_stale_label(void) {
    fk_start();
    fk_add(1, "", "");
    fk_spool *loose = fk_add(9, "\"CC2 Canvas 2\"", "\"S\""); loose->weightless = 1;     /* never imported: stays unlinked */
    fk_spool *mine = fk_add(10, "\"Dryer\"", ""); mine->weightless = 1;
    setup_printer();
    put_in(1, add_linked("aaaaaaaaaaaaaaa1", "1"));
    cycle();
    assert(spools.count == 1);                                       /* 9 and 10 have no weight, so they are not imported */
    assert(fk_slot_is(1, "\"CC2 Canvas 2\"") && fk_slot_is(9, "") && fk_slot_is(10, "\"Dryer\""));
    pthread_mutex_lock(&fk.mu); assert(!strcmp(fk_find(9)->shelf, "\"S\"")); pthread_mutex_unlock(&fk.mu);
    fk_finish(); teardown();
    puts("PASS: a Spoolman spool that is not on this printer loses a label of ours (the key belongs to this printer); other choices stay");
}

static void test_relinked_spool_moves_its_label(void) {
    fk_start();
    fk_add(1, "", ""); fk_add(2, "", "");
    setup_printer();
    spool_entry *a = add_linked("aaaaaaaaaaaaaaa1", "1");
    add_linked("aaaaaaaaaaaaaaa2", "2");
    put_in(0, a);
    cycle();
    assert(fk_slot_is(1, "\"CC2 Canvas 1\""));
    /* Linked to another Spoolman spool (and the other local one deleted): the old Spoolman spool is no longer on this
     * printer, the new one is in tray 1. */
    spools.count = 1;
    snprintf(a->spoolman_id, sizeof(a->spoolman_id), "2"); a->spoolman_gen++;
    cycle();
    /* The new link gets the label; the old Spoolman spool is imported again as a new local spool (it is not in a slot). */
    assert(fk_slot_is(2, "\"CC2 Canvas 1\"") && fk_slot_is(1, ""));
    fk_finish(); teardown();
    puts("PASS: relinking a spool in a slot moves its label to the new Spoolman spool and removes it from the old one");
}

static void test_guards(void) {
    fk_start();
    fk_add(1, "", ""); fk_add(2, "\"CC2 Canvas 4\"", "");
    setup_printer();
    spool_entry *a = add_linked("aaaaaaaaaaaaaaa1", "1");
    add_linked("aaaaaaaaaaaaaaa2", "2");
    put_in(0, a);

    /* Off means off: no field request, no write, and the same requests as without the feature. */
    spools.spoolman_slot_sync = 0;
    cycle();
    int lists_off = fk_count(&fk.lists), gets_off = fk_count(&fk.gets);
    assert(fk_count(&fk.patches) == 0 && fk_count(&fk.field_gets) == 0 && fk_count(&fk.other) == 0);
    assert(slot_result_is("off") && fk_slot_is(1, "") && fk_slot_is(2, "\"CC2 Canvas 4\""));
    fk_zero_counts();
    spools.spoolman_slot_sync = 1;
    spools.slots[0].spool[0] = 0;                /* nothing in a slot, nothing to clear for 1: 2 differs */
    put_in(3, a);
    pthread_mutex_lock(&fk.mu); fk_find(2)->slot[0] = 0; snprintf(fk_find(1)->slot, sizeof(fk_find(1)->slot), "\"CC2 Canvas 4\""); pthread_mutex_unlock(&fk.mu);
    cycle();
    assert(fk_count(&fk.lists) == lists_off && fk_count(&fk.gets) == gets_off);   /* the reads are the sync's own: none added */
    assert(fk_count(&fk.patches) == 0 && fk_count(&fk.field_gets) == 0);          /* already right: nothing written */
    spools.slots[3].spool[0] = 0;
    put_in(0, a);

    /* Spool tracking off: the printer does not follow the trays, so nothing is written. */
    spools.enabled = 0;
    fk_zero_counts(); cycle();
    assert(fk_count(&fk.patches) == 0 && fk_count(&fk.field_gets) == 0 && slot_result_is("tracking_off"));
    spools.enabled = 1;

    /* The address changed and the old connections wait for the user's choice: nothing is written. */
    a->spoolman_stale = 1;
    fk_zero_counts(); cycle();
    assert(fk_count(&fk.patches) == 0 && fk_count(&fk.field_gets) == 0 && slot_result_is("waiting"));
    a->spoolman_stale = 0;

    /* The settings change while the cycle reads the list: the cycle writes nothing for the server that was left. */
    fk.list_delay_ms = 300;
    fk_zero_counts();
    virtual_now += SPOOLMAN_TICK_MS;
    spoolman_tick(virtual_now);
    sleep_ms(100);
    atomic_store(&spoolman_live_epoch, spoolman_epoch + 1);
    wait_worker();
    assert(fk_count(&fk.patches) == 0);
    spoolman_tick(virtual_now + 1);              /* the main loop sets the generation back */
    fk.list_delay_ms = 0;
    pthread_mutex_lock(&spoolman_status_mutex); assert(spoolman_status.slot_pending == 1); pthread_mutex_unlock(&spoolman_status_mutex);

    /* The next cycle writes it: self-healing. */
    cycle();
    assert(fk_slot_is(1, "\"CC2 Canvas 1\"") && slot_result_is("ok"));

    /* A disabled integration sends nothing at all. */
    spools.slots[0].spool[0] = 0;
    spools.spoolman_enabled = 0;
    fk_zero_counts(); cycle();
    assert(fk_count(&fk.patches) == 0 && fk_count(&fk.lists) == 0 && fk_slot_is(1, "\"CC2 Canvas 1\""));
    fk_finish(); teardown();
    puts("PASS: off sends nothing new; tracking off, the open old-connections question, a settings change during the cycle and a paused sync write nothing; the next cycle heals");
}

static void test_field_problems_are_told_not_retried_blindly(void) {
    static const struct { const char *fields; const char *result; const char *choice; } cases[] = {
        {"[]", "field_missing", ""},
        {"[{\"key\":\"cc2_slot\",\"field_type\":\"text\"}]", "field_type", ""},
        {"[{\"key\":\"cc2_slot\",\"field_type\":\"choice\",\"choices\":[\"CC2 Canvas 1\",\"CC2 Canvas 2\",\"CC2 Canvas 3\",\"CC2 Canvas 4\",\"CC2 External\"],\"multi_choice\":true}]", "field_type", ""},
        {"[{\"key\":\"cc2_slot\",\"field_type\":\"choice\",\"choices\":[\"CC2 Canvas 1\",\"CC2 Canvas 2\",\"CC2 Canvas 3\",\"CC2 Canvas 4\"],\"multi_choice\":false}]", "choice_missing", "CC2 External"},
        {"[{\"key\":\"other\",\"field_type\":\"choice\",\"choices\":[\"CC2 Canvas 1\"],\"multi_choice\":false}]", "field_missing", ""},
        {"not json", "failed", ""},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        fk_start();
        fk.fields = cases[i].fields;
        fk_add(1, "", ""); fk_add(2, "", "");
        setup_printer();
        put_in(0, add_linked("aaaaaaaaaaaaaaa1", "1"));
        put_in(1, add_linked("aaaaaaaaaaaaaaa2", "2"));
        cycle();
        assert(fk_count(&fk.patches) == 0 && fk_count(&fk.field_gets) == 1);
        assert(slot_result_is(cases[i].result) && strstr(response, "\"pending\":2"));
        char choice[64]; snprintf(choice, sizeof(choice), "\"choice\":\"%s\"", cases[i].choice);
        assert(strstr(response, choice));
        /* The status line of the sync itself is not touched: the sync is fine. */
        assert(strstr(response, "\"result\":\"ok\""));
        cycle();                                            /* asked again next cycle, once: the user may have added it */
        assert(fk_count(&fk.patches) == 0 && fk_count(&fk.field_gets) == 2);
        fk_finish(); teardown();
    }
    puts("PASS: a missing field, a field of another type, a multi choice field, a missing choice and an unreadable field list are told in GET /api/spoolman; nothing is written; asked once per cycle");
}

static void test_spoolman_before_0_26_cannot_clear(void) {
    fk_start();
    fk.old_no_null = 1;
    fk_add(1, "\"CC2 Canvas 2\"", ""); fk_add(2, "\"CC2 Canvas 3\"", ""); fk_add(3, "", "");
    setup_printer();
    add_linked("aaaaaaaaaaaaaaa1", "1");
    add_linked("aaaaaaaaaaaaaaa2", "2");
    put_in(0, add_linked("aaaaaaaaaaaaaaa3", "3"));
    cycle();
    /* The first clear is refused (422); the second is not tried; the set after them is still made. */
    assert(fk_slot_is(1, "\"CC2 Canvas 2\"") && fk_slot_is(2, "\"CC2 Canvas 3\"") && fk_slot_is(3, "\"CC2 Canvas 1\""));
    assert(fk_count(&fk.patches) == 2 && slot_result_is("clear_unsupported") && strstr(response, "\"http\":422"));
    assert(strstr(response, "\"written\":1,\"cleared\":0,\"pending\":2"));
    fk_finish(); teardown();
    puts("PASS: a Spoolman before 0.26 that refuses null: values are still set, the clear is told (clear_unsupported) and not hammered");
}

static void test_refusals_stop_the_cycle_and_failures_heal(void) {
    fk_start();
    fk.patch_status = 400;
    fk_add(1, "", ""); fk_add(2, "", "");
    setup_printer();
    put_in(0, add_linked("aaaaaaaaaaaaaaa1", "1"));
    put_in(1, add_linked("aaaaaaaaaaaaaaa2", "2"));
    cycle();
    assert(fk_count(&fk.patches) == 1 && slot_result_is("refused") && strstr(response, "\"http\":400") && strstr(response, "\"pending\":2"));
    /* A 200 that does not show the value: the server does not keep it, so this is refused too. */
    pthread_mutex_lock(&fk.mu); fk.patch_status = 0; fk.patch_ignore = 1; pthread_mutex_unlock(&fk.mu);
    fk_zero_counts(); cycle();
    assert(fk_count(&fk.patches) == 1 && slot_result_is("refused"));
    /* A server error: failed, written again by the next cycle. */
    pthread_mutex_lock(&fk.mu); fk.patch_ignore = 0; fk.patch_status = 503; pthread_mutex_unlock(&fk.mu);
    fk_zero_counts(); cycle();
    assert(fk_count(&fk.patches) == 1 && slot_result_is("failed") && strstr(response, "\"http\":503"));
    int logs = spoolman_log_count;
    pthread_mutex_lock(&fk.mu); fk.patch_status = 0; pthread_mutex_unlock(&fk.mu);
    fk_zero_counts(); cycle();
    assert(fk_slot_is(1, "\"CC2 Canvas 1\"") && fk_slot_is(2, "\"CC2 Canvas 2\"") && fk_count(&fk.patches) == 2 && slot_result_is("ok"));
    assert(spoolman_log_count == logs + 1);                  /* one line when it is well again, none per cycle */
    cycle(); cycle();
    assert(spoolman_log_count == logs + 1);
    /* Nothing listens any more: the sync says unreachable as before; the slot field says failed only if it had to write. */
    fk_finish();
    spools.slots[1].spool[0] = 0;
    cycle();
    teardown();
    puts("PASS: a refused write stops the cycle's writes and is told; a 200 that does not keep the value is refused; a server error heals next cycle; log lines only on change");
}

static void test_settings_endpoint_and_persistence(void) {
    setup_printer();
    spools.spoolman_slot_sync = 0;
    spool_entry *a = add_linked("aaaaaaaaaaaaaaa1", "1");
    a->spoolman_unsent = 3.5;
    snprintf(spools.spoolman_url, sizeof(spools.spoolman_url), "http://192.0.2.9:7912");
    unsigned epoch = spoolman_epoch;
    assert(call(spoolman_config_response, "slot_sync=1\nslot_key=printer_two") == 200);
    assert(spools.spoolman_slot_sync && !strcmp(spoolman_slot_key_of(&spools), "printer_two"));
    /* Not a change of server: same generation, the pending grams stay where they were, nothing on the list. */
    assert(spoolman_epoch == epoch && spools.held_count == 0 && a->spoolman_unsent == 3.5 && !a->spoolman_stale);
    assert(spoolman_last_tick_ms == -SPOOLMAN_TICK_MS);       /* the next tick writes them */
    assert(call(spoolman_config_response, "slot_key=Printer-2") == 400 && strstr(response, "\"code\":\"spoolman_bad_slot_key\""));
    assert(call(spoolman_config_response, "slot_sync=yes") == 400 && strstr(response, "\"code\":\"spoolman_bad_flag\""));
    assert(!strcmp(spoolman_slot_key_of(&spools), "printer_two"));
    assert(call(spoolman_config_response, "slot_key=") == 200 && !strcmp(spoolman_slot_key_of(&spools), "cc2_slot"));
    assert(call(spoolman_config_response, "slot_key=printer_two") == 200);

    /* GET /api/spools and GET /api/spoolman say what is set. */
    assert(call(spools_get_handler, "") == 200 && strstr(response, "\"spoolman_slot_sync\":true,\"spoolman_slot_key\":\"printer_two\""));
    assert(slot_result_is("never") && strstr(response, "\"key\":\"printer_two\"") && strstr(response, "\"enabled\":true,\"key\""));

    /* Saved with the library, back after a restart. */
    spools_load();
    assert(spools_available && spools.spoolman_slot_sync && !strcmp(spools.spoolman_slot_key, "printer_two"));
    /* A file from before the field has neither key: off, default key. A key Spoolman would not take is the default. */
    size_t length = 0; char *data = spools_encode(&spools, &length);
    char *at = strstr(data, ",\"spoolman_slot_sync\":true,\"spoolman_slot_key\":\"printer_two\"");
    assert(at);
    memmove(at, at + strlen(",\"spoolman_slot_sync\":true,\"spoolman_slot_key\":\"printer_two\""),
            strlen(at + strlen(",\"spoolman_slot_sync\":true,\"spoolman_slot_key\":\"printer_two\"")) + 1);
    FILE *f = fopen(spools_path, "wb"); assert(f); fputs(data, f); fclose(f); free(data);
    spools_load();
    assert(spools_available && spools.count == 1 && !spools.spoolman_slot_sync && !strcmp(spoolman_slot_key_of(&spools), "cc2_slot"));
    data = spools_encode(&spools, &length);
    at = strstr(data, "\"spoolman_slot_key\":\"cc2_slot\"");
    assert(at); memcpy(at + 21, "CC2-SL", 6);
    f = fopen(spools_path, "wb"); assert(f); fputs(data, f); fclose(f); free(data);
    spools_load();
    assert(spools_available && spools.count == 1 && !strcmp(spoolman_slot_key_of(&spools), "cc2_slot"));

    /* A backup carries neither key (bk_spools() takes only the keys it knows), and a restore starts with it off. */
    spools.spoolman_slot_sync = 1;
    snprintf(spools.spoolman_slot_key, sizeof(spools.spoolman_slot_key), "printer_two");
    data = spools_encode_ex(&spools, &length, 1);
    assert(!strstr(data, "spoolman_slot"));
    spool_store *restored = malloc(sizeof(*restored));
    const char *end = data + length, *root = json_skip_space(data, end), *root_end = json_container_end(root, end);
    assert(root_end && bk_spools(root, root_end, restored));
    assert(!restored->spoolman_slot_sync && !restored->spoolman_slot_key[0]);
    free(restored); free(data);
    teardown();
    puts("PASS: POST /api/spoolman slot_sync/slot_key are checked and are no change of server; they survive a restart; older files and bad keys load as off/default; backups carry neither");
}

static void test_worst_case_request_fits(void) {
    fk_start();
    fk_add(1, "", "");
    setup_printer();
    /* The longest base path, login and key there can be: the PATCH must still go out whole. */
    char url[SPOOLMAN_URL_MAX + 1], base[SPOOLMAN_PATH_MAX];
    memset(base, 'p', sizeof(base) - 1); base[0] = '/'; base[sizeof(base) - 1] = 0;
    snprintf(url, sizeof(url), "http://127.0.0.1:%d%s", fk.port, base);
    snprintf(spools.spoolman_url, sizeof(spools.spoolman_url), "%s", url);
    char auth[SPOOLMAN_AUTH_MAX + 1]; memset(auth, 'a', SPOOLMAN_AUTH_MAX); auth[1] = ':'; auth[SPOOLMAN_AUTH_MAX] = 0;
    snprintf(spools.spoolman_basic_auth, sizeof(spools.spoolman_basic_auth), "%s", auth);
    char key[SPOOLMAN_SLOT_KEY_MAX + 1]; memset(key, 'k', SPOOLMAN_SLOT_KEY_MAX); key[SPOOLMAN_SLOT_KEY_MAX] = 0;
    snprintf(spools.spoolman_slot_key, sizeof(spools.spoolman_slot_key), "%s", key);
    pthread_mutex_lock(&fk.mu);
    snprintf(fk.key, sizeof(fk.key), "%s", key);
    static char fields[512];
    snprintf(fields, sizeof(fields), "[{\"key\":\"%s\",\"field_type\":\"choice\",\"choices\":[\"CC2 Canvas 1\",\"CC2 Canvas 2\",\"CC2 Canvas 3\",\"CC2 Canvas 4\",\"CC2 External\"],\"multi_choice\":false}]", key);
    fk.fields = fields;
    pthread_mutex_unlock(&fk.mu);
    put_in(SPOOL_EXTERNAL, add_linked("aaaaaaaaaaaaaaa1", "999999999999999"));     /* the longest Spoolman id */
    pthread_mutex_lock(&fk.mu); fk.sp[0].id = 999999999999999LL; pthread_mutex_unlock(&fk.mu);
    cycle();
    assert(fk_count(&fk.patches) == 1 && fk_slot_is(999999999999999LL, "\"CC2 External\"") && slot_result_is("ok"));
    fk_finish(); teardown();
    puts("PASS: the longest base path, login and key still fit the request");
}

static void test_no_extra_object_is_not_guessed(void) {
    fk_start();
    fk.no_extra = 1;                    /* a proxy or an old server that leaves `extra` out */
    fk_add(1, "\"CC2 Canvas 3\"", "");
    setup_printer();
    put_in(0, add_linked("aaaaaaaaaaaaaaa1", "1"));
    cycle();
    assert(fk_count(&fk.patches) == 0 && fk_count(&fk.field_gets) == 0 && slot_result_is("ok"));
    fk_finish(); teardown();
    puts("PASS: a spool read without its extra object is not written: what it holds is unknown");
}


/* ---- the printer name, renaming, a new key, creating the field ------------------------------------------------ */

static char prefs_path[64];
static void prefs_setup(void) {
    snprintf(prefs_path, sizeof(prefs_path), "prefs-slot-test-%ld.json", (long)getpid());
    ui_preferences_path = prefs_path; unlink(prefs_path);
    printer_name_load();
}
static void prefs_get_handler(int fd, const char *b, size_t l) { (void)b; (void)l; preferences_get_response(fd); }
static void system_info_handler(int fd, const char *b, size_t l) { (void)b; (void)l; system_info_response(fd, NULL); }
static void field_handler(int fd, const char *b, size_t l) { (void)b; (void)l; spoolman_slot_field_response(fd); }
static int prefs_put(const char *json) { return call(preferences_put_response, json); }
static void wait_field(void) {
    for (int i = 0; i < 4000; ++i) {
        pthread_mutex_lock(&spoolman_field_mutex); int busy = spoolman_field_busy; pthread_mutex_unlock(&spoolman_field_mutex);
        if (!busy) return;
        sleep_ms(5);
    }
    assert(!"field worker did not finish");
}
static int file_has(const char *path, const char *text) {
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    char body[2048]; size_t n = fread(body, 1, sizeof(body) - 1, f); fclose(f); body[n] = 0;
    return strstr(body, text) != NULL;
}
#define LABELS_BAR(n) n " Canvas 1|" n " Canvas 2|" n " Canvas 3|" n " Canvas 4|" n " External"

static void test_printer_name_setting(void) {
    prefs_setup();
    setup_printer();                     /* the library is there: a rename retires the old labels */
    assert(!strcmp(printer_name_get(), "CC2"));
    assert(call(prefs_get_handler, "") == 200 && strstr(response, "\"printer_name\":\"CC2\""));
    assert(prefs_put("{\"printer_name\": \"Farm 07 left\"}") == 200 && !strcmp(printer_name_get(), "Farm 07 left"));
    assert(file_has(prefs_path, "\"printer_name\":\"Farm 07 left\""));
    assert(call(prefs_get_handler, "") == 200 && strstr(response, "\"printer_name\":\"Farm 07 left\""));
    assert(call(system_info_handler, "") == 200 && strstr(response, "\"printer_name\":\"Farm 07 left\""));
    /* The old name's labels are to be removed under the key in use. */
    assert(spools.slot_retired_count == 1 && !strcmp(spools.slot_retired[0].name, "CC2") && !strcmp(spools.slot_retired[0].key, "cc2_slot"));
    /* Without a Spoolman address nothing was written there: a rename leaves the library as it is. */
    char url[SPOOLMAN_URL_MAX + 1]; snprintf(url, sizeof(url), "%s", spools.spoolman_url);
    spools.spoolman_url[0] = 0;
    assert(prefs_put("{\"printer_name\":\"Farm 07 temp\"}") == 200 && spools.slot_retired_count == 1);
    assert(prefs_put("{\"printer_name\":\"Farm 07 left\"}") == 200 && spools.slot_retired_count == 1);
    snprintf(spools.spoolman_url, sizeof(spools.spoolman_url), "%s", url);
    static const char *const bad[] = {"{\"printer_name\":\" lead\"}", "{\"printer_name\":\"trail \"}", "{\"printer_name\":\"a\\\"b\"}",
        "{\"printer_name\":\"\"}", "{\"printer_name\":\"<b>\"}", "{\"printer_name\":\"twenty-five characters xx\"}", "{\"printer_name\":\"a  b\"}",
        "{\"printer_name\":7}"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        assert(prefs_put(bad[i]) == 400);
        assert(!strcmp(printer_name_get(), "Farm 07 left"));
    }
    /* Other preferences keep it; the default is not written, so the file is what older versions know. */
    assert(prefs_put("{\"theme\":\"light\"}") == 200 && !strcmp(printer_name_get(), "Farm 07 left"));
    assert(prefs_put("{\"printer_name\":\"CC2\"}") == 200 && !strcmp(printer_name_get(), "CC2") && !file_has(prefs_path, "printer_name"));
    assert(spools.slot_retired_count == 2);       /* Farm 07 left's labels go too */
    /* Backups: the name is carried when it is not the default, checked, and otherwise left out. */
    char out[512], custom[CUSTOM_JSON_MAX+1];
    const char *with = "{\"language\":\"en\",\"theme\":\"dark\",\"quick1\":\"home:ALL\",\"quick2\":\"system:heaters_off\",\"quick3\":\"system:fans_off\","
                       "\"quick4\":\"system:motors_off\",\"camera_persistent\":false,\"printer_name\":\"Left\"}";
    assert(bk_preferences(with, with + strlen(with), out, custom) && strstr(out, "\"printer_name\":\"Left\""));
    const char *plain = "{\"language\":\"en\",\"theme\":\"dark\",\"quick1\":\"home:ALL\",\"quick2\":\"system:heaters_off\",\"quick3\":\"system:fans_off\","
                        "\"quick4\":\"system:motors_off\",\"camera_persistent\":false,\"printer_name\":\"CC2\"}";
    assert(bk_preferences(plain, plain + strlen(plain), out, custom) && !strstr(out, "printer_name"));
    const char *bad_name = "{\"language\":\"en\",\"theme\":\"dark\",\"quick1\":\"home:ALL\",\"quick2\":\"system:heaters_off\",\"quick3\":\"system:fans_off\","
                           "\"quick4\":\"system:motors_off\",\"camera_persistent\":false,\"printer_name\":\"a/b\"}";
    assert(!bk_preferences(bad_name, bad_name + strlen(bad_name), out, custom));
    /* The bed calibration default is carried only when on and must be a boolean. */
    const char *adaptive_on = "{\"language\":\"en\",\"theme\":\"dark\",\"quick1\":\"home:ALL\",\"quick2\":\"system:heaters_off\",\"quick3\":\"system:fans_off\","
                              "\"quick4\":\"system:motors_off\",\"camera_persistent\":false,\"adaptive_leveling\":true}";
    assert(bk_preferences(adaptive_on, adaptive_on + strlen(adaptive_on), out, custom) &&
           strstr(out, "\"adaptive_leveling\":true") && !strstr(out, "printer_name"));
    const char *adaptive_bad = "{\"language\":\"en\",\"theme\":\"dark\",\"quick1\":\"home:ALL\",\"quick2\":\"system:heaters_off\",\"quick3\":\"system:fans_off\","
                               "\"quick4\":\"system:motors_off\",\"camera_persistent\":false,\"adaptive_leveling\":\"yes\"}";
    assert(!bk_preferences(adaptive_bad, adaptive_bad + strlen(adaptive_bad), out, custom));
    assert(prefs_put("{\"adaptive_leveling\":true}") == 200 && preferences_adaptive_leveling());
    assert(call(prefs_get_handler, "") == 200 && strstr(response, "\"adaptive_leveling\":true"));
    assert(prefs_put("{\"adaptive_leveling\":false}") == 200 && !preferences_adaptive_leveling() &&
           !file_has(prefs_path, "adaptive_leveling"));
    /* The retired pairs survive a restart; an old library without them loads with none. */
    assert(spools_save() == 0);
    spools_load();
    assert(spools_available && spools.slot_retired_count == 2 && !strcmp(spools.slot_retired[1].name, "Farm 07 left"));
    unlink(prefs_path); teardown();
    puts("PASS: printer name: saved with the preferences (not written when default), checked, in GET /api/preferences and /api/v1/system/info, in backups only when set; a rename retires the old labels");
}

static void test_rename_moves_labels(void) {
    prefs_setup();
    fk_start();
    pthread_mutex_lock(&fk.mu);
    fk.reg_on = 1;
    fk_reg_add("cc2_slot", "CC2 slot", "choice", 0, LABELS_BAR("CC2") "|" LABELS_BAR("Right") "|Dryer");
    pthread_mutex_unlock(&fk.mu);
    fk_add(1, "\"CC2 Canvas 1\"", "\"A\""); fk_add(2, "\"CC2 Canvas 2\"", ""); fk_add(3, "\"Right Canvas 3\"", "");
    fk_spool *loose = fk_add(9, "\"CC2 External\"", ""); loose->weightless = 1;
    setup_printer();
    spool_entry *a = add_linked("aaaaaaaaaaaaaaa1", "1");
    add_linked("aaaaaaaaaaaaaaa2", "2"); add_linked("aaaaaaaaaaaaaaa3", "3");
    put_in(0, a);
    cycle();
    /* 2 is in no slot and holds this printer's label: removed. 3 holds another printer's label: kept. 9 is not linked: removed. */
    assert(fk_slot_is(1, "\"CC2 Canvas 1\"") && fk_slot_is(2, "") && fk_slot_is(3, "\"Right Canvas 3\"") && fk_slot_is(9, ""));
    pthread_mutex_lock(&fk.mu); snprintf(fk_find(9)->slot, 160, "\"CC2 External\""); pthread_mutex_unlock(&fk.mu);
    /* Renamed: the field has no "Left" choices yet, so nothing is written and the card says which choice is missing. */
    assert(prefs_put("{\"printer_name\":\"Left\"}") == 200 && spools.slot_retired_count == 1);
    fk_zero_counts(); cycle();
    assert(fk_count(&fk.patches) == 0 && slot_result_is("choice_missing") && strstr(response, "\"choice\":\"Left Canvas 1\"") &&
           strstr(response, "\"name\":\"Left\",\"labels\":[\"Left Canvas 1\""));
    /* Create field in Spoolman: the five Left labels are added, the CC2 and Right ones kept. */
    assert(call(field_handler, "") == 202);
    wait_field();
    assert(slot_result_is("choice_missing") && strstr(response, "\"create\":{\"busy\":false,\"result\":\"updated\",\"http\":200,\"added\":5}"));
    pthread_mutex_lock(&fk.mu);
    assert(fk.field_posts == 1 && fk.reg_n == 1 && fk.reg[0].n == 16 && !strcmp(fk.reg[0].choices[0], "CC2 Canvas 1") &&
           !strcmp(fk.reg[0].choices[10], "Dryer") && !strcmp(fk.reg[0].choices[11], "Left Canvas 1") && !strcmp(fk.reg[0].name, "CC2 slot"));
    pthread_mutex_unlock(&fk.mu);
    /* The next tick starts a cycle at once: the spool in tray 1 gets the new label, the old name's values go, another
     * printer's stay; then nothing is left of the old name and it is taken off the list. */
    fk_zero_counts();
    spoolman_tick(virtual_now + 2);
    wait_worker();
    spoolman_tick(virtual_now + 3);
    assert(fk_slot_is(1, "\"Left Canvas 1\"") && fk_slot_is(9, "") && fk_slot_is(3, "\"Right Canvas 3\"") && fk_count(&fk.patches) == 2);
    assert(spools.slot_retired_count == 0 && slot_result_is("ok"));
    fk_zero_counts(); cycle();
    assert(fk_count(&fk.patches) == 0);
    /* Asked again with everything there: nothing to add, nothing sent. */
    assert(call(field_handler, "") == 202); wait_field();
    assert(slot_result_is("ok") && strstr(response, "\"result\":\"already\"") && fk_count(&fk.field_posts) == 1);
    fk_finish(); unlink(prefs_path); teardown();
    puts("PASS: a renamed printer: missing choices told, Create field adds them (old ones kept), the next cycle writes the new labels and removes the old name's, another printer's labels stay");
}

static void test_key_change_moves_values(void) {
    prefs_setup();
    fk_start();
    pthread_mutex_lock(&fk.mu);
    fk.reg_on = 1;
    fk_reg_add("cc2_slot", "CC2 slot", "choice", 0, LABELS_BAR("CC2") "|" LABELS_BAR("Right"));
    pthread_mutex_unlock(&fk.mu);
    fk_add(1, "", ""); fk_add(2, "\"Right Canvas 1\"", ""); fk_add(3, "", "");
    setup_printer();
    spool_entry *a = add_linked("aaaaaaaaaaaaaaa1", "1");
    add_linked("aaaaaaaaaaaaaaa2", "2"); add_linked("aaaaaaaaaaaaaaa3", "3");
    put_in(SPOOL_EXTERNAL, a);
    cycle();
    assert(fk_slot_is(1, "\"CC2 External\""));
    /* A new key: the fake now answers the old key's values as the second one. */
    assert(call(spoolman_config_response, "slot_key=printer_two") == 200);
    assert(spools.slot_retired_count == 1 && !strcmp(spools.slot_retired[0].key, "cc2_slot") && !strcmp(spools.slot_retired[0].name, "CC2"));
    pthread_mutex_lock(&fk.mu);
    snprintf(fk.key, sizeof(fk.key), "printer_two"); snprintf(fk.key2, sizeof(fk.key2), "cc2_slot");
    for (int i = 0; i < fk.n; ++i) { memcpy(fk.sp[i].slot2, fk.sp[i].slot, sizeof(fk.sp[i].slot2)); fk.sp[i].slot[0] = 0; }
    pthread_mutex_unlock(&fk.mu);
    /* Spoolman has no field printer_two yet: told, nothing written, not even the old values removed. */
    fk_zero_counts(); cycle();
    assert(fk_count(&fk.patches) == 0 && slot_result_is("field_missing") && strstr(response, "\"key\":\"printer_two\""));
    assert(call(field_handler, "") == 202); wait_field();
    assert(strstr(status_json(), "\"create\":{\"busy\":false,\"result\":\"created\",\"http\":200,\"added\":5}"));
    pthread_mutex_lock(&fk.mu);
    assert(fk.reg_n == 2 && !strcmp(fk.reg[1].key, "printer_two") && !strcmp(fk.reg[1].type, "choice") && !fk.reg[1].multi &&
           fk.reg[1].n == 5 && !strcmp(fk.reg[1].choices[4], "CC2 External") && !strcmp(fk.reg[1].name, "CC2 slot"));
    pthread_mutex_unlock(&fk.mu);
    fk_zero_counts();
    spoolman_tick(virtual_now + 2); wait_worker(); spoolman_tick(virtual_now + 3);
    /* The value moves: set under the new key, removed under the old one; another printer's stays. */
    assert(fk_slot_is(1, "\"CC2 External\""));
    pthread_mutex_lock(&fk.mu);
    assert(!fk_find(1)->slot2[0] && !strcmp(fk_find(2)->slot2, "\"Right Canvas 1\""));
    pthread_mutex_unlock(&fk.mu);
    assert(fk_count(&fk.patches) == 2 && spools.slot_retired_count == 0);
    fk_zero_counts(); cycle();
    assert(fk_count(&fk.patches) == 0);
    fk_finish(); unlink(prefs_path); teardown();
    puts("PASS: a new key: Create field makes it, the values move to it and are removed under the old key; another printer's values stay");
}

static void test_retired_key_without_field_is_dropped(void) {
    prefs_setup();
    fk_start();
    pthread_mutex_lock(&fk.mu);
    fk.reg_on = 1;
    fk_reg_add("cc2_slot", "CC2 slot", "choice", 0, LABELS_BAR("CC2"));
    snprintf(fk.key2, sizeof(fk.key2), "gone_key");
    pthread_mutex_unlock(&fk.mu);
    fk_add(1, "", "");
    setup_printer();
    put_in(0, add_linked("aaaaaaaaaaaaaaa1", "1"));
    spoolman_slot_identity_changed("gone_key", "CC2");
    cycle();
    /* The field of the earlier key is gone in Spoolman (with its values): nothing to remove, the pair is dropped. */
    assert(fk_slot_is(1, "\"CC2 Canvas 1\"") && fk_count(&fk.patches) == 1 && spools.slot_retired_count == 0);
    fk_finish(); unlink(prefs_path); teardown();
    puts("PASS: an earlier key whose field Spoolman no longer has is dropped without a write");
}

static void test_create_field_answers(void) {
    prefs_setup();
    fk_start();
    setup_printer();
    pthread_mutex_lock(&fk.mu); fk.reg_on = 1; pthread_mutex_unlock(&fk.mu);
    /* No field: a single choice field with the five labels. */
    assert(call(field_handler, "") == 202); wait_field();
    assert(strstr(status_json(), "\"create\":{\"busy\":false,\"result\":\"created\",\"http\":200,\"added\":5}"));
    pthread_mutex_lock(&fk.mu);
    assert(strstr(fk.last_field_post, "\"field_type\":\"choice\"") && strstr(fk.last_field_post, "\"multi_choice\":false") &&
           strstr(fk.last_field_post, "\"choices\":[\"CC2 Canvas 1\",\"CC2 Canvas 2\",\"CC2 Canvas 3\",\"CC2 Canvas 4\",\"CC2 External\"]"));
    /* An existing field with choices of its own, a default and an order: kept as they are, the missing labels added. */
    fk.reg_n = 0;
    fk_field *f = fk_reg_add("cc2_slot", "Where", "choice", 0, "Shelf|CC2 Canvas 2");
    snprintf(f->def, sizeof(f->def), "\\\"Shelf\\\""); f->order = 7;
    pthread_mutex_unlock(&fk.mu);
    assert(call(field_handler, "") == 202); wait_field();
    assert(strstr(status_json(), "\"result\":\"updated\",\"http\":200,\"added\":4"));
    pthread_mutex_lock(&fk.mu);
    assert(strstr(fk.last_field_post, "\"name\":\"Where\"") && strstr(fk.last_field_post, "\"order\":7") &&
           strstr(fk.last_field_post, "\"default_value\":\"\\\"Shelf\\\"\"") &&
           strstr(fk.last_field_post, "\"choices\":[\"Shelf\",\"CC2 Canvas 2\",\"CC2 Canvas 1\",\"CC2 Canvas 3\",\"CC2 Canvas 4\",\"CC2 External\"]"));
    assert(fk.reg[0].n == 6 && !strcmp(fk.reg[0].choices[0], "Shelf"));
    /* A field of another type, or a multiple choice one: told, nothing sent. */
    fk.reg_n = 0; fk_reg_add("cc2_slot", "Where", "text", 0, NULL); fk.field_posts = 0;
    pthread_mutex_unlock(&fk.mu);
    assert(call(field_handler, "") == 202); wait_field();
    assert(strstr(status_json(), "\"result\":\"field_type\"") && fk_count(&fk.field_posts) == 0);
    pthread_mutex_lock(&fk.mu); fk.reg_n = 0; fk_reg_add("cc2_slot", "Where", "choice", 1, "A"); pthread_mutex_unlock(&fk.mu);
    assert(call(field_handler, "") == 202); wait_field();
    assert(strstr(status_json(), "\"result\":\"field_type\"") && fk_count(&fk.field_posts) == 0);
    /* Spoolman refuses: told with the status. */
    pthread_mutex_lock(&fk.mu); fk.reg_n = 0; fk.field_post_status = 400; pthread_mutex_unlock(&fk.mu);
    assert(call(field_handler, "") == 202); wait_field();
    assert(strstr(status_json(), "\"result\":\"refused\",\"http\":400"));
    /* Refusals of the request itself. */
    spools.spoolman_enabled = 0;
    assert(call(field_handler, "") == 409 && strstr(response, "\"code\":\"spoolman_off\""));
    spools.spoolman_enabled = 1; spools.spoolman_url[0] = 0;
    assert(call(field_handler, "") == 400 && strstr(response, "\"code\":\"spoolman_no_url\""));
    /* Spoolman down: failed. */
    fk_finish();
    snprintf(spools.spoolman_url, sizeof(spools.spoolman_url), "http://127.0.0.1:%d", fk.port);
    assert(call(field_handler, "") == 202); wait_field();
    assert(strstr(status_json(), "\"result\":\"failed\""));
    /* A result for another server is not shown. */
    assert(call(spoolman_config_response, "url=http://127.0.0.1:1") == 200);
    assert(strstr(status_json(), "\"create\":{\"busy\":false,\"result\":\"none\""));
    unlink(prefs_path); teardown();
    puts("PASS: Create field: a new single choice field with the five labels; an existing one keeps name, order, default and choices and gets the missing labels; wrong type, refusal, down, disabled and no address are told");
}

/* Review of #460: a rename while the slot field is off must not make every cycle read the whole Spoolman list. With a
 * full library the sync stops after the page on which it has seen every linked spool; an earlier key/name pair to
 * clean turns that off, so a pair that nothing retires (the field is off) would cost a full read every two minutes. */
static int list_reads_in_one_cycle(void) {
    fk_zero_counts(); cycle();
    return fk_count(&fk.lists);
}
static void test_rename_with_the_field_off_reads_no_more(void) {
    prefs_setup();
    fk_start();
    fk_add(1, "", "");
    for (int i = 0; i < 25; ++i) { fk_spool *w = fk_add(100 + i, "", ""); w->weightless = 1; }   /* two pages of 20 */
    setup_printer();
    spools.spoolman_slot_sync = 0;
    add_linked("aaaaaaaaaaaaaaa1", "1");
    while (spools.count < SPOOLS_MAX) {                                   /* a full library: nothing is imported */
        spool_entry *sp = &spools.spools[spools.count];
        memset(sp, 0, sizeof(*sp));
        snprintf(sp->id, sizeof(sp->id), "%016x", 0xb0000 + spools.count);
        snprintf(sp->material, sizeof(sp->material), "PLA"); snprintf(sp->color, sizeof(sp->color), "#123456");
        sp->diameter = 1.75; sp->density = 1.24; sp->net = 1000; sp->remaining = 500; sp->spoolman_base = -1;
        spools.count++;
    }
    assert(list_reads_in_one_cycle() == 1);                              /* stops after the first page */
    /* The field was never on: a rename records nothing. */
    assert(prefs_put("{\"printer_name\":\"Left\"}") == 200 && spools.slot_retired_count == 0);
    assert(list_reads_in_one_cycle() == 1);
    /* It was on once (it may have written), then switched off: the pair is kept for later, and costs nothing now. */
    assert(call(spoolman_config_response, "slot_sync=1") == 200 && spools.spoolman_slot_used);
    assert(call(spoolman_config_response, "slot_sync=0") == 200 && spools.spoolman_slot_used && !spools.spoolman_slot_sync);
    assert(prefs_put("{\"printer_name\":\"Right\"}") == 200 && spools.slot_retired_count == 1);
    assert(list_reads_in_one_cycle() == 1 && fk_count(&fk.field_gets) == 0 && fk_count(&fk.patches) == 0);
    assert(list_reads_in_one_cycle() == 1 && spools.slot_retired_count == 1);
    /* On, but not writing this cycle (spool tracking off): the same. */
    spools.spoolman_slot_sync = 1; spools.enabled = 0;
    assert(list_reads_in_one_cycle() == 1 && spools.slot_retired_count == 1);
    spools.enabled = 1;
    /* Writing again: one full read cleans the pair up (nothing of it is left), then the early stop is back. */
    assert(list_reads_in_one_cycle() == 2 && spools.slot_retired_count == 0);
    assert(list_reads_in_one_cycle() == 1);
    /* The flag survives a restart. */
    assert(spools_save() == 0); spools_load();
    assert(spools_available && spools.spoolman_slot_used);
    fk_finish(); unlink(prefs_path); teardown();
    puts("PASS: a rename while the slot field is off records nothing (never on) or only waits (on before): no full list read per cycle; once writing, one full read cleans up");
}

int main(void) {
    setvbuf(stdout, NULL, _IOLBF, 1024);
    spools_clock = clock_fake; spools_wall = wall_fake;
    test_value_mapping();
    test_set_move_replace_and_clear();
    test_body_holds_only_the_slot_key();
    test_unlinked_spools_lose_a_stale_label();
    test_relinked_spool_moves_its_label();
    test_guards();
    test_field_problems_are_told_not_retried_blindly();
    test_spoolman_before_0_26_cannot_clear();
    test_refusals_stop_the_cycle_and_failures_heal();
    test_settings_endpoint_and_persistence();
    test_worst_case_request_fits();
    test_no_extra_object_is_not_guessed();
    test_printer_name_setting();
    test_rename_moves_labels();
    test_key_change_moves_values();
    test_retired_key_without_field_is_dropped();
    test_create_field_answers();
    test_rename_with_the_field_off_reads_no_more();
    return 0;
}
