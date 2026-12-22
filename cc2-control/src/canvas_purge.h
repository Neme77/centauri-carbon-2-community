/* M6211 defaults. Only edit our two overrides, never the base printer_dsp.cfg.
 * The native program may regenerate autosave.cfg from older in-memory settings.
 * Keep the expected pair outside that file and compare on every explicit read. */
static const char *purge_receipt_path = "/opt/usr/cc2-control-canvas-purge";
enum { PURGE_DEFAULT = -1, PURGE_KEEP = -2 };

typedef struct {
    int value[2];
    size_t begin[2], end[2], insert;
} purge_section;

typedef struct {
    purge_section base, saved;
    char *file;
    size_t length;
    char boot[64], record[96], revision[65];
    int expected[2], pending, conflict, foreign;
} purge_state;

static int purge_number(const char *s, size_t n, int k, int *out) {
    if (!n || n > 3 || (n > 1 && s[0] == '0')) return 0;
    int v = 0;
    for (size_t j = 0; j < n; j++) {
        if (s[j] < '0' || s[j] > '9') return 0;
        v = 10 * v + s[j] - '0';
    }
    if (k ? (v < 10 || v > 300) : v > 255) return 0;
    *out = v;
    return 1;
}

static int purge_parse(const char *s, size_t n, int saved, purge_section *r) {
    *r = (purge_section){.value = {PURGE_DEFAULT, PURGE_DEFAULT}};
    if (memchr(s, 0, n) || memchr(s, '\r', n)) return 0;
    /* find_autosave_data searches for the complete header including its
     * leading LF. A marker at byte zero looks valid but would be ignored. */
    static const char header[] = AUTOSAVE_MARKER "\n#*# DO NOT EDIT THIS BLOCK OR BELOW. The contents are auto-generated.\n#*#";
    const char *mark = saved ? strstr(s, AUTOSAVE_MARKER) : NULL;
    if (saved && (!mark || mark == s || mark[-1] != '\n' || strstr(mark + 1, AUTOSAVE_MARKER) ||
                  strncmp(mark, header, sizeof(header) - 1) ||
                  (mark[sizeof(header) - 1] && mark[sizeof(header) - 1] != '\n'))) return 0;
    int inside = 0, trailing = 0;
    for (size_t p = 0, next; p < n; p = next) {
        size_t eol = autosave_line_end(s, n, p);
        next = eol < n ? eol + 1 : n;
        const char *a = s + p, *b = s + eol;
        if (saved && a >= mark) {
            if (a == b) { trailing = 1; continue; }
            if (trailing || b - a < 3 || memcmp(a, "#*#", 3) || (b - a > 3 && a[3] != ' ')) return 0;
            a += 3;
        }
        while (a < b && isspace((unsigned char)*a)) a++;
        if (saved && s + p < mark && b - a >= 3 && !memcmp(a, "#*#", 3)) return 0;
        if (a == b || *a == '#' || *a == ';') continue;
        if (*a == '[') {
            const char *last = memchr(a, ']', (size_t)(b - a));
            if (!last) return 0;
            const char *name = a + 1, *end = last;
            while (name < end && isspace((unsigned char)*name)) name++;
            while (name < end && isspace((unsigned char)end[-1])) end--;
            inside = end - name == 10 && !strncasecmp(name, "canvas_dev", 10);
            if (inside) {
                if (r->insert || b - a != 12 || memcmp(a, "[canvas_dev]", 12) ||
                    (saved && (s + p < mark || a != s + p + 4 || a[-1] != ' '))) return 0;
                r->insert = next;
            }
            continue;
        }
        if (!inside || !strchr("IiKk", *a)) continue;
        if (a + 1 < b && (isalnum((unsigned char)a[1]) || a[1] == '_')) continue;
        int k = *a == 'K';
        if ((!k && *a != 'I') || r->value[k] != PURGE_DEFAULT ||
            (saved && (a != s + p + 4 || a[-1] != ' '))) return 0;
        a++;
        while (a < b && isspace((unsigned char)*a)) a++;
        if (a == b || (*a != '=' && *a != ':')) return 0;
        a++;
        while (a < b && isspace((unsigned char)*a)) a++;
        const char *v = a;
        while (a < b && isdigit((unsigned char)*a)) a++;
        if (!purge_number(v, (size_t)(a - v), k, &r->value[k])) return 0;
        while (a < b && isspace((unsigned char)*a)) a++;
        if (a != b && (saved || (*a != '#' && *a != ';'))) return 0;
        r->begin[k] = p;
        r->end[k] = next;
    }
    return saved || (r->value[0] >= 0 && r->value[1] >= 0);
}

/* Retain unknown keys, comments, other sections and unchanged lines byte for byte. */
static char *purge_edit(const purge_state *s, const int want[2], size_t *length) {
    char *out = malloc(s->length + 100);
    if (!out) return NULL;
    size_t at = 0;
    const purge_section *r = &s->saved;
    size_t insert = r->insert ? r->insert : s->length;
    /* A bare blank line inside the generated block invalidates it for the
     * native reader. Keep all trailing LFs at the end of the new section. */
    if (!r->insert) while (insert && s->file[insert - 1] == '\n') insert--;
    for (size_t p = 0; p <= s->length;) {
        if (p == insert) {
            if (at && out[at - 1] != '\n') out[at++] = '\n';
            if (!r->insert) at += (size_t)sprintf(out + at, "#*#\n#*#\n#*# [canvas_dev]\n");
            for (int k = 0; k < 2; k++)
                if (want[k] >= 0 && r->value[k] != want[k])
                    at += (size_t)sprintf(out + at, "#*# %c = %d\n", "IK"[k], want[k]);
            if (!r->insert && insert < s->length) at--;
        }
        if (p == s->length) break;
        size_t end = p;
        for (int k = 0; k < 2; k++)
            if (r->value[k] >= 0 && r->value[k] != want[k] && r->begin[k] == p) end = r->end[k];
        if (end > p) p = end;
        else out[at++] = s->file[p++];
    }
    out[at] = 0;
    purge_section check;
    if (at > AUTOSAVE_FILE_MAX || !purge_parse(out, at, 1, &check) ||
        check.value[0] != want[0] || check.value[1] != want[1]) {
        free(out);
        return NULL;
    }
    *length = at;
    return out;
}

static int purge_read_record(purge_state *s) {
    s->expected[0] = s->expected[1] = PURGE_DEFAULT;
    if (!canvas_unload_boot_id(s->boot, sizeof(s->boot))) return 0;
    struct stat st;
    if (lstat(purge_receipt_path, &st)) return errno == ENOENT;
    if (!S_ISREG(st.st_mode)) return 0;
    size_t n = 0;
    char *data = plates_read_file(purge_receipt_path, sizeof(s->record) - 1, &n);
    if (!data) return 0;
    char boot[64];
    int i, k, used = 0;
    int valid = sscanf(data, "v1 %63s %3d %3d%n", boot, &i, &k, &used) == 3 &&
        n == (size_t)used && i >= -1 && i <= 255 && (k == -1 || (k >= 10 && k <= 300));
    if (valid) {
        memcpy(s->record, data, n + 1);
        s->expected[0] = i;
        s->expected[1] = k;
        s->pending = !strcmp(s->boot, boot);
    }
    free(data);
    return valid;
}

static int purge_pending(void) {
    if (access(purge_receipt_path, F_OK) != 0) return 0;
    purge_state s = {0};
    return purge_read_record(&s) && s.pending;
}

static int purge_load(purge_state *s) {
    *s = (purge_state){0};
    size_t base_len = 0;
    struct stat st;
    if (!purge_read_record(s) || lstat(printer_autosave_path, &st) || !S_ISREG(st.st_mode)) return 0;
    char *base = plates_read_file(printer_config_path, CANVAS_UNLOAD_CONFIG_MAX, &base_len);
    if (!base) return 0;
    s->file = plates_read_file(printer_autosave_path, AUTOSAVE_FILE_MAX, &s->length);
    if (!s->file || !purge_parse(base, base_len, 0, &s->base) ||
        !purge_parse(s->file, s->length, 1, &s->saved)) {
        free(base);
        free(s->file);
        s->file = NULL;
        return 0;
    }
    sha256_state hash;
    sha256_init(&hash);
    sha256_update(&hash, (const unsigned char *)base, base_len + 1);
    sha256_update(&hash, (const unsigned char *)s->file, s->length + 1);
    sha256_update(&hash, (const unsigned char *)s->record, strlen(s->record) + 1);
    sha256_update(&hash, (const unsigned char *)s->boot, strlen(s->boot));
    sha256_hex(&hash, s->revision);
    free(base);
    for (int k = 0; k < 2; k++) {
        if (s->saved.value[k] == s->expected[k]) continue;
        if (s->saved.value[k] >= 0) s->foreign = 1;
        if (s->record[0]) s->conflict = 1;
    }
    return 1;
}

static void purge_response(int fd) {
    purge_state s;
    if (!purge_load(&s)) {
        plates_reply(fd, 200, "{\"editable\":false,\"reason\":\"layout\"}\n");
        return;
    }
    char json[512];
    snprintf(json, sizeof(json),
        "{\"revision\":\"%s\",\"editable\":%s,\"pending\":%s,\"conflict\":%s,"
        "\"base\":[%d,%d],\"saved\":[%d,%d],\"expected\":[%d,%d]}\n",
        s.revision, s.foreign ? "false" : "true", s.pending ? "true" : "false",
        s.conflict ? "true" : "false", s.base.value[0], s.base.value[1],
        s.saved.value[0], s.saved.value[1], s.expected[0], s.expected[1]);
    free(s.file);
    plates_reply(fd, 200, json);
}

static int purge_action(const char *v, size_t n, int k, int *out) {
    if (n == 4 && !memcmp(v, "keep", 4)) *out = PURGE_KEEP;
    else if (n == 7 && !memcmp(v, "default", 7)) *out = PURGE_DEFAULT;
    else return purge_number(v, n, k, out);
    return 1;
}

static int purge_request(const char *body, size_t n, int want[2]) {
    if (n < 68 || n > 80 || body[64] != ':' || memchr(body, 0, n)) return 0;
    for (int j = 0; j < 64; j++) if (!strchr("0123456789abcdef", body[j])) return 0;
    const char *a = body + 65, *sep = memchr(a, ':', n - 65);
    return sep && purge_action(a, (size_t)(sep - a), 0, &want[0]) &&
        purge_action(sep + 1, (size_t)(body + n - sep - 1), 1, &want[1]);
}

/* The caller checks authentication, printer readiness and other staged changes.
 * Record intent first. If interrupted, the next read detects a mismatch rather
 * than automatically replaying a possibly obsolete edit. */
static int purge_commit(const purge_state *s, int want[2]) {
    if (s->foreign) return 409;
    for (int k = 0; k < 2; k++) {
        if (want[k] == PURGE_KEEP) {
            if (s->saved.value[k] != s->expected[k]) return 409;
            want[k] = s->saved.value[k];
        }
    }
    int changed = want[0] != s->saved.value[0] || want[1] != s->saved.value[1];
    if (!changed && !s->conflict) return 200;
    size_t n = 0;
    char *next = changed ? purge_edit(s, want, &n) : NULL;
    char backup[PATH_MAX_LOCAL], record[96];
    if (changed && (!next || !autosave_backup_path(backup, sizeof(backup)))) {
        free(next);
        return 409;
    }
    int count = snprintf(record, sizeof(record), "v1 %s %d %d", s->boot, want[0], want[1]);
    purge_state check;
    int ok = purge_load(&check) && !strcmp(check.revision, s->revision);
    free(check.file);
    if (!ok) { free(next); return 409; }
    if (count < 1 || (size_t)count >= sizeof(record) ||
        plates_replace_file(purge_receipt_path, NULL, record, (size_t)count, 0600)) {
        free(next);
        return 500;
    }
    if (changed && plates_replace_file(printer_autosave_path, backup, next, n, autosave_mode())) {
        if (s->record[0])
            (void)plates_replace_file(purge_receipt_path, NULL, s->record, strlen(s->record), 0600);
        else unlink(purge_receipt_path);
        free(next);
        return 500;
    }
    ok = purge_load(&check) && check.pending && !check.foreign && !check.conflict &&
         !strcmp(check.record, record) && (!changed || (check.length == n && !memcmp(check.file, next, n)));
    free(check.file);
    free(next);
    return ok ? 200 : 409;
}

static void purge_save_response(int fd, const mqtt_client *mqtt, const char *body, size_t n) {
    int want[2];
    if (!purge_request(body, n, want)) { plates_fail(fd, 400, "Invalid purge settings"); return; }
    const char *reason = other_autosave_guard();
    if (!reason) reason = plates_printer_ready(mqtt);
    if (reason || plates_cal.stage || plates_background_active()) {
        plates_fail(fd, 409, reason ? reason : "Bed mesh calibration in progress");
        return;
    }
    purge_state s;
    if (!purge_load(&s)) { plates_fail(fd, 409, "Cannot safely edit the Canvas settings"); return; }
    int status = memcmp(body, s.revision, 64) ? 409 : purge_commit(&s, want);
    free(s.file);
    if (status != 200) { plates_fail(fd, status, "Reload and review the saved Canvas settings"); return; }
    purge_response(fd);
}
