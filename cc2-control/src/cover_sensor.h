/* Front cover sensor bypass for printed covers without a magnet (firmware error 707).
 *
 * The vendor configuration registers toolhead:PB0 twice: [cover_switch_sensor] switch_pin
 * (CoverSensor in elegoo/extras/cover_switch_sensor.cpp) and [canvas_dev] nozzle_fan_off_pin
 * (canvas_dev.cpp). Both pins must keep the same polarity (pins.cpp lookup_pin), so the
 * magnetless-cover override inverts both values together in the SAVE_CONFIG block of
 * autosave.cfg. The base printer_dsp.cfg is never edited.
 *
 * The native program keeps the block it read at boot in memory and rewrites autosave.cfg
 * from it on SAVE_CONFIG, so an override written after boot is lost by a later native save
 * (issue #267). A staging marker records the printer restart that loads it at boot; the
 * override then persists across later saves. While staged, other CC2-side SAVE_CONFIG paths
 * are refused and a native save that dropped it is reported as a conflict. */
#ifndef CC2_COVER_SENSOR_H
#define CC2_COVER_SENSOR_H
#define COVER_SENSOR_CONFIG_MAX (256 * 1024)
static const char *cover_sensor_pending_path = "/tmp/cc2-control-cover-sensor-pending";
static int cover_sensor_restart_requested;

typedef struct {
    char chip[32], pin[16];
    int pullup; /* 0 none, 1 pull-up (^), -1 pull-down (~) */
    int invert;
} cover_pin;

static int cover_pin_equal(const cover_pin *a, const cover_pin *b) {
    return !strcmp(a->chip, b->chip) && !strcmp(a->pin, b->pin) &&
           a->pullup == b->pullup && a->invert == b->invert;
}

/* Mirrors the firmware's parse_pin: optional pullup prefix, optional ! inversion, [chip:]pin.
 * Any whitespace inside is refused; characters outside [A-Za-z0-9_] are refused. */
static int cover_pin_parse(const char *text, size_t length, cover_pin *out) {
    *out = (cover_pin){0};
    size_t start = 0, end = length;
    while (start < end && isspace((unsigned char)text[start])) start++;
    while (end > start && isspace((unsigned char)text[end - 1])) end--;
    char buf[80]; size_t n = 0;
    for (size_t i = start; i < end; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (isspace(c)) return 0;
        if (n + 1 >= sizeof(buf)) return 0;
        buf[n++] = (char)c;
    }
    buf[n] = 0;
    if (!n) return 0;
    size_t at = 0;
    if (buf[at] == '^' || buf[at] == '~') { out->pullup = buf[at] == '^' ? 1 : -1; at++; }
    if (buf[at] == '!') { out->invert = 1; at++; }
    if (!buf[at]) return 0;
    const char *colon = strchr(buf + at, ':');
    const char *pin = buf + at;
    if (colon) {
        size_t clen = (size_t)(colon - (buf + at));
        if (!clen || clen >= sizeof(out->chip)) return 0;
        memcpy(out->chip, buf + at, clen); out->chip[clen] = 0;
        pin = colon + 1;
    } else {
        snprintf(out->chip, sizeof(out->chip), "mcu");
    }
    size_t plen = strlen(pin);
    if (!plen || plen >= sizeof(out->pin)) return 0;
    for (const char *p = pin; *p; ++p)
        if (!isalnum((unsigned char)*p) && *p != '_') return 0;
    for (const char *p = out->chip; *p; ++p)
        if (!isalnum((unsigned char)*p) && *p != '_') return 0;
    memcpy(out->pin, pin, plen + 1);
    return 1;
}

static int cover_pin_text(const cover_pin *p, int invert, char *out, size_t cap) {
    int n = snprintf(out, cap, "%s%s%s:%s",
                     p->pullup > 0 ? "^" : p->pullup < 0 ? "~" : "",
                     invert ? "!" : "", p->chip, p->pin);
    return n > 0 && (size_t)n < cap;
}

/* Reads the two stock pins from the vendor printer_dsp.cfg text (INI: '#' comments anywhere,
 * case-insensitive names, '=' or ':', last value wins). Supported only when both keys occur
 * and point at the same pin with the same polarity. */
static int cover_config_pins(const char *text, size_t length, cover_pin *stock) {
    cover_pin sw = {0}, fan = {0};
    int have_sw = 0, have_fan = 0, section = 0;
    if (!text) return 0;
    for (size_t p = 0, next; p < length; p = next) {
        size_t eol = p;
        while (eol < length && text[eol] != '\n') eol++;
        next = eol < length ? eol + 1 : length;
        const char *a = text + p, *b = text + eol;
        if (b > a && b[-1] == '\r') b--;
        const char *hash = memchr(a, '#', (size_t)(b - a));
        if (hash) b = hash;
        while (a < b && isspace((unsigned char)*a)) a++;
        while (b > a && isspace((unsigned char)b[-1])) b--;
        if (a == b) continue;
        if (*a == '[') {
            const char *rb = memchr(a, ']', (size_t)(b - a));
            if (!rb) { section = 0; continue; }
            const char *name = a + 1, *end = rb;
            while (name < end && isspace((unsigned char)*name)) name++;
            while (end > name && isspace((unsigned char)end[-1])) end--;
            section = (end - name == 19 && !strncasecmp(name, "cover_switch_sensor", 19)) ? 1 :
                      (end - name == 10 && !strncasecmp(name, "canvas_dev", 10)) ? 2 : 0;
            continue;
        }
        if (!section) continue;
        const char *sep = memchr(a, '=', (size_t)(b - a));
        const char *colon = memchr(a, ':', (size_t)(b - a));
        if (!sep || (colon && colon < sep)) sep = colon;
        if (!sep) continue;
        const char *ke = sep;
        while (ke > a && isspace((unsigned char)ke[-1])) ke--;
        const char *vs = sep + 1;
        while (vs < b && isspace((unsigned char)*vs)) vs++;
        const char *ve = b;
        while (ve > vs && isspace((unsigned char)ve[-1])) ve--;
        size_t klen = (size_t)(ke - a);
        if (section == 1 && klen == 10 && !strncasecmp(a, "switch_pin", 10)) {
            have_sw = cover_pin_parse(vs, (size_t)(ve - vs), &sw);
            if (!have_sw) return 0;
        } else if (section == 2 && klen == 18 && !strncasecmp(a, "nozzle_fan_off_pin", 18)) {
            have_fan = cover_pin_parse(vs, (size_t)(ve - vs), &fan);
            if (!have_fan) return 0;
        }
    }
    if (!have_sw || !have_fan || !cover_pin_equal(&sw, &fan)) return 0;
    *stock = sw;
    return 1;
}

typedef struct {
    int found, keys, has_key;
    char value[80];
    size_t header_start, header_end, line_start, line_end;
} cover_section;

typedef struct { cover_section sw, fan; } cover_autosave;

/* Strict reader for the SAVE_CONFIG block of autosave.cfg. Returns 1 when the block layout is
 * the one the native program writes and the target section/key headers are canonical, else -1.
 * Sections may be absent; foreign layouts are never edited. */
static int cover_autosave_parse(const char *s, size_t n, cover_autosave *a) {
    memset(a, 0, sizeof(*a));
    if (!s || memchr(s, 0, n) || memchr(s, '\r', n)) return -1;
    /* find_autosave_data searches for the complete header including its leading LF. */
    static const char header[] = AUTOSAVE_MARKER "\n#*# DO NOT EDIT THIS BLOCK OR BELOW. The contents are auto-generated.\n#*#";
    const size_t header_len = sizeof(header) - 1;
    const char *mark = strstr(s, AUTOSAVE_MARKER);
    if (!mark || mark == s || mark[-1] != '\n' || strstr(mark + 1, AUTOSAVE_MARKER) ||
        strncmp(mark, header, header_len) ||
        (mark[header_len] && mark[header_len] != '\n')) return -1;
    const size_t mark_off = (size_t)(mark - s), header_end_off = mark_off + header_len;
    int trailing = 0, target = 0;
    for (size_t p = 0, next; p < n; p = next) {
        size_t eol = autosave_line_end(s, n, p);
        next = eol < n ? eol + 1 : n;
        const char *l = s + p, *e = s + eol;
        if (p < mark_off) {
            const char *t = l;
            while (t < e && isspace((unsigned char)*t)) t++;
            if (e - t >= 3 && !memcmp(t, "#*#", 3)) return -1;
            continue;
        }
        if (p < header_end_off) continue;
        if (l == e) { trailing = 1; continue; }
        if (trailing || e - l < 3 || memcmp(l, "#*#", 3) || (e - l > 3 && l[3] != ' ')) return -1;
        const char *payload = l + 3;
        while (payload < e && isspace((unsigned char)*payload)) payload++;
        if (payload == e) continue; /* bare #*# separator line */
        if (*payload == '#' || *payload == ';') continue;
        if (*payload == '[') {
            const char *rb = memchr(payload, ']', (size_t)(e - payload));
            if (!rb) return -1;
            const char *nm = payload + 1, *ne = rb;
            while (nm < ne && isspace((unsigned char)*nm)) nm++;
            while (ne > nm && isspace((unsigned char)ne[-1])) ne--;
            size_t nlen = (size_t)(ne - nm);
            int kind = (nlen == 19 && !strncasecmp(nm, "cover_switch_sensor", 19)) ? 1 :
                       (nlen == 10 && !strncasecmp(nm, "canvas_dev", 10)) ? 2 : 0;
            if (kind) {
                const char *want = kind == 1 ? "#*# [cover_switch_sensor]" : "#*# [canvas_dev]";
                if ((size_t)(e - l) != strlen(want) || memcmp(l, want, strlen(want))) return -1;
                cover_section *sec = kind == 1 ? &a->sw : &a->fan;
                if (sec->found) return -1;
                sec->found = 1; sec->header_start = p; sec->header_end = next;
                target = kind;
            } else {
                target = 0;
            }
            continue;
        }
        if (!target) continue;
        cover_section *sec = target == 1 ? &a->sw : &a->fan;
        const char *sep = memchr(payload, '=', (size_t)(e - payload));
        const char *colon = memchr(payload, ':', (size_t)(e - payload));
        if (!sep || (colon && colon < sep)) sep = colon;
        if (!sep) { sec->keys++; continue; }
        const char *ke = sep;
        while (ke > payload && isspace((unsigned char)ke[-1])) ke--;
        size_t klen = (size_t)(ke - payload);
        int is_target = (target == 1 && klen == 10 && !strncasecmp(payload, "switch_pin", 10)) ||
                        (target == 2 && klen == 18 && !strncasecmp(payload, "nozzle_fan_off_pin", 18));
        if (is_target) {
            if (sec->has_key) return -1;
            const char *vs = sep + 1, *ve = e;
            while (vs < ve && isspace((unsigned char)*vs)) vs++;
            while (ve > vs && isspace((unsigned char)ve[-1])) ve--;
            size_t vlen = (size_t)(ve - vs);
            if (!vlen || vlen >= sizeof(sec->value)) return -1;
            memcpy(sec->value, vs, vlen); sec->value[vlen] = 0;
            sec->has_key = 1; sec->line_start = p; sec->line_end = next;
        }
        sec->keys++;
    }
    return 1;
}

/* 1 both overrides equal the toggled stock pins (sensor disabled), 0 no override at all,
 * -1 a foreign, partial or unparseable override. */
static int cover_autosave_state(const cover_autosave *a, const cover_pin *stock) {
    if (!a->sw.has_key && !a->fan.has_key) return 0;
    if (!a->sw.has_key || !a->fan.has_key) return -1;
    cover_pin sw, fan, want = *stock;
    want.invert = !stock->invert;
    if (!cover_pin_parse(a->sw.value, strlen(a->sw.value), &sw) ||
        !cover_pin_parse(a->fan.value, strlen(a->fan.value), &fan)) return -1;
    return cover_pin_equal(&sw, &want) && cover_pin_equal(&fan, &want) ? 1 : -1;
}

static int cover_append(char *out, size_t cap, size_t *at, const char *text, size_t length) {
    if (*at + length > cap) return 0;
    memcpy(out + *at, text, length); *at += length;
    return 1;
}

/* Copy of autosave.cfg with both overrides set (disable) or removed (!disable). Bytes outside
 * the edited lines are retained; NULL on an unknown layout, foreign values or parse-back error. */
static char *cover_autosave_rewrite(const char *text, size_t length, int disable,
                                    const cover_pin *stock, size_t *out_length) {
    cover_autosave a;
    if (cover_autosave_parse(text, length, &a) != 1) return NULL;
    int state = cover_autosave_state(&a, stock);
    if (state < 0) return NULL;
    char expected[96];
    if (!cover_pin_text(stock, !stock->invert, expected, sizeof(expected))) return NULL;
    size_t cap = length + 1024;
    char *out = malloc(cap);
    if (!out) return NULL;
    size_t at = 0;
    int remove_sw_header = !disable && a.sw.found && a.sw.has_key && a.sw.keys == 1;
    int remove_fan_header = !disable && a.fan.found && a.fan.has_key && a.fan.keys == 1;
    for (size_t p = 0; p < length;) {
        size_t eol = autosave_line_end(text, length, p);
        size_t next = eol < length ? eol + 1 : length;
        int had_nl = eol < length;
        if ((remove_sw_header && p == a.sw.header_start) ||
            (remove_fan_header && p == a.fan.header_start)) { p = next; continue; }
        /* Separator lines directly before a removed header go with it. */
        if (eol - p == 3 && !memcmp(text + p, "#*#", 3)) {
            size_t q = next;
            while (q < length) {
                size_t qe = autosave_line_end(text, length, q);
                if (!((qe - q == 3 && !memcmp(text + q, "#*#", 3)) ||
                      (qe - q == 4 && !memcmp(text + q, "#*# ", 4)))) break;
                q = qe < length ? qe + 1 : length;
            }
            if ((remove_sw_header && q == a.sw.header_start) ||
                (remove_fan_header && q == a.fan.header_start)) { p = next; continue; }
        }
        int is_sw_key = disable && a.sw.has_key && p == a.sw.line_start;
        int is_fan_key = disable && a.fan.has_key && p == a.fan.line_start;
        if (is_sw_key || is_fan_key) {
            char line[160];
            int n = snprintf(line, sizeof(line), "#*# %s = %s%s",
                             is_sw_key ? "switch_pin" : "nozzle_fan_off_pin", expected, had_nl ? "\n" : "");
            if (n <= 0 || (size_t)n >= sizeof(line) || !cover_append(out, cap, &at, line, (size_t)n)) {
                free(out); return NULL;
            }
            p = next; continue;
        }
        if (!disable && ((a.sw.has_key && p == a.sw.line_start) ||
                         (a.fan.has_key && p == a.fan.line_start))) { p = next; continue; }
        int sw_header_insert = disable && a.sw.found && !a.sw.has_key && p == a.sw.header_start;
        int fan_header_insert = disable && a.fan.found && !a.fan.has_key && p == a.fan.header_start;
        if (!cover_append(out, cap, &at, text + p, next - p)) { free(out); return NULL; }
        if (sw_header_insert || fan_header_insert) {
            char line[160];
            int n;
            if (!had_nl) {
                if (!cover_append(out, cap, &at, "\n", 1)) { free(out); return NULL; }
                n = snprintf(line, sizeof(line), "#*# %s = %s",
                             sw_header_insert ? "switch_pin" : "nozzle_fan_off_pin", expected);
            } else {
                n = snprintf(line, sizeof(line), "#*# %s = %s\n",
                             sw_header_insert ? "switch_pin" : "nozzle_fan_off_pin", expected);
            }
            if (n <= 0 || (size_t)n >= sizeof(line) || !cover_append(out, cap, &at, line, (size_t)n)) {
                free(out); return NULL;
            }
        }
        p = next;
    }
    if (disable && (!a.sw.found || !a.fan.found)) {
        size_t trails = 0;
        while (at > 0 && out[at - 1] == '\n') { at--; trails++; }
        char section[256];
        if (!a.sw.found) {
            int n = snprintf(section, sizeof(section),
                             "\n#*#\n#*#\n#*# [cover_switch_sensor]\n#*# switch_pin = %s", expected);
            if (n <= 0 || (size_t)n >= sizeof(section) || !cover_append(out, cap, &at, section, (size_t)n)) {
                free(out); return NULL;
            }
        }
        if (!a.fan.found) {
            int n = snprintf(section, sizeof(section),
                             "\n#*#\n#*#\n#*# [canvas_dev]\n#*# nozzle_fan_off_pin = %s", expected);
            if (n <= 0 || (size_t)n >= sizeof(section) || !cover_append(out, cap, &at, section, (size_t)n)) {
                free(out); return NULL;
            }
        }
        for (size_t i = 0; i < trails; ++i)
            if (!cover_append(out, cap, &at, "\n", 1)) { free(out); return NULL; }
    }
    if (at > AUTOSAVE_FILE_MAX) { free(out); return NULL; }
    out[at] = 0;
    cover_autosave check;
    if (cover_autosave_parse(out, at, &check) != 1 ||
        cover_autosave_state(&check, stock) != (disable ? 1 : 0)) { free(out); return NULL; }
    *out_length = at;
    return out;
}

static int cover_sensor_pending_record(int *expected) {
    char now[64]; size_t length = 0;
    if (expected) *expected = -1;
    char *text = plates_read_file(cover_sensor_pending_path, 128, &length);
    if (!text) return errno != ENOENT;
    if (!canvas_unload_boot_id(now, sizeof(now))) { free(text); return 1; }
    char *line = strchr(text, '\n');
    size_t id_length = line ? (size_t)(line - text) : length;
    if (id_length != strlen(now) || memcmp(text, now, id_length)) {
        free(text); unlink(cover_sensor_pending_path); return 0;
    }
    if (line && expected) {
        const char *value = line + 1;
        if ((value[0] == '0' || value[0] == '1') && value[1] == 0) *expected = value[0] - '0';
    }
    free(text); return 1;
}

static int cover_sensor_pending(void) { return cover_sensor_pending_record(NULL); }

static int cover_sensor_pending_intact(void) {
    int expected = -1;
    if (!cover_sensor_pending_record(&expected)) return 1;
    if (expected < 0) return 0;
    size_t length = 0;
    cover_pin stock;
    char *base = plates_read_file(printer_config_path, COVER_SENSOR_CONFIG_MAX, &length);
    int ok = base && cover_config_pins(base, length, &stock);
    free(base);
    if (!ok) return 0;
    cover_autosave a;
    char *text = plates_read_file(printer_autosave_path, AUTOSAVE_FILE_MAX, &length);
    ok = text && cover_autosave_parse(text, length, &a) == 1 &&
         cover_autosave_state(&a, &stock) == expected;
    free(text);
    return ok;
}

static void cover_sensor_state(int fd, int status) {
    size_t length = 0;
    cover_pin stock;
    char *base = plates_read_file(printer_config_path, COVER_SENSOR_CONFIG_MAX, &length);
    int supported = base && cover_config_pins(base, length, &stock);
    free(base);
    cover_autosave a;
    char *text = plates_read_file(printer_autosave_path, AUTOSAVE_FILE_MAX, &length);
    int autosave_ok = text && cover_autosave_parse(text, length, &a) == 1;
    free(text);
    int state = supported && autosave_ok ? cover_autosave_state(&a, &stock) : -1;
    int custom = supported && autosave_ok && state < 0;
    int editable = supported && autosave_ok && state >= 0;
    int expected = -1, pending = cover_sensor_pending_record(&expected);
    int conflict = pending && (!autosave_ok || !supported || expected < 0 || state != expected);
    const char *restart = "none";
    if (cover_sensor_restart_requested) {
        if (reboot_pending) restart = "restarting";
        else if (strcmp(reboot_error, "none")) {
            restart = reboot_error; cover_sensor_restart_requested = 0;
        }
    }
    const char *value = expected < 0 ? "null" : expected ? "true" : "false";
    char body[384];
    int n = snprintf(body, sizeof(body),
        "{\"ok\":true,\"supported\":%s,\"editable\":%s,\"disabled\":%s,\"custom\":%s,"
        "\"pending_restart\":%s,\"pending_conflict\":%s,\"pending_value\":%s,\"restart\":\"%s\"}\n",
        supported ? "true" : "false", editable ? "true" : "false", state == 1 ? "true" : "false",
        custom ? "true" : "false", pending && !conflict ? "true" : "false", conflict ? "true" : "false",
        value, restart);
    plates_reply(fd, n > 0 && (size_t)n < sizeof(body) ? status : 500, body);
}

static void cover_sensor_response(int fd) { cover_sensor_state(fd, 200); }

/* Body: "disable" to bypass a magnetless cover, "enable" to restore the stock sensor. */
static void cover_sensor_save_response(int fd, const mqtt_client *mqtt, const char *body, size_t body_len) {
    while (body_len && isspace((unsigned char)*body)) { body++; body_len--; }
    while (body_len && isspace((unsigned char)body[body_len - 1])) body_len--;
    int disable = body_len == 7 && !memcmp(body, "disable", 7);
    int enable = body_len == 6 && !memcmp(body, "enable", 6);
    if (!disable && !enable) { plates_fail(fd, 400, "Use disable or enable"); return; }
    if (purge_pending()) { plates_fail(fd, 409, "Restart after changing Canvas purge settings first"); return; }
    if (rotation_pending()) {
        plates_fail(fd, 409, "A rotation distance change needs a restart before changing the cover sensor"); return;
    }
    if (canvas_unload_pending()) {
        plates_fail(fd, 409, "A Canvas pull-back change needs a restart before changing the cover sensor"); return;
    }
    if (plates.pending[0]) {
        plates_fail(fd, 409, "A plate mesh change needs a restart before changing the cover sensor"); return;
    }
    if (nx_pending()) {
        plates_fail(fd, 409, "A nozzle expansion change needs a restart before changing the cover sensor"); return;
    }
    if (plates_cal.stage) { plates_fail(fd, 409, "A bed mesh calibration is running"); return; }
    if (cell_active()) { plates_fail(fd, 409, "Finish the load-cell calibration session first"); return; }
    const char *busy = plates_printer_ready(mqtt);
    if (busy) { plates_fail(fd, 409, busy); return; }
    size_t length = 0;
    cover_pin stock;
    char *base = plates_read_file(printer_config_path, COVER_SENSOR_CONFIG_MAX, &length);
    int supported = base && cover_config_pins(base, length, &stock);
    free(base);
    if (!supported) {
        plates_fail(fd, 409, "The printer configuration has no supported front cover sensor"); return;
    }
    char *file = plates_read_file(printer_autosave_path, AUTOSAVE_FILE_MAX, &length);
    if (!file) { plates_fail(fd, 500, "Cannot read the printer configuration"); return; }
    cover_autosave a;
    if (cover_autosave_parse(file, length, &a) != 1) {
        free(file);
        plates_fail(fd, 409, "The printer's autosave.cfg has a layout CC2 Control does not edit"); return;
    }
    if (cover_autosave_state(&a, &stock) < 0) {
        free(file);
        plates_fail(fd, 409, "autosave.cfg already overrides the cover sensor pins differently"); return;
    }
    size_t new_length = 0;
    char *updated = cover_autosave_rewrite(file, length, disable, &stock, &new_length);
    if (!updated) {
        free(file);
        plates_fail(fd, 409, "The printer's autosave.cfg has a layout CC2 Control does not edit"); return;
    }
    if (new_length == length && !memcmp(updated, file, length) && cover_sensor_pending_intact()) {
        free(file); free(updated); cover_sensor_state(fd, 200); return;
    }
    char backup[PATH_MAX_LOCAL], boot[64];
    size_t again_length = 0;
    char *again = plates_read_file(printer_autosave_path, AUTOSAVE_FILE_MAX, &again_length);
    int unchanged = again && again_length == length && !memcmp(again, file, length);
    free(again); free(file);
    if (!unchanged) {
        free(updated); plates_fail(fd, 409, "The printer changed its configuration meanwhile; try again"); return;
    }
    int already_pending = cover_sensor_pending();
    size_t previous_length = 0;
    char *previous = already_pending ? plates_read_file(cover_sensor_pending_path, 128, &previous_length) : NULL;
    char record[96];
    if ((already_pending && !previous) || !canvas_unload_boot_id(boot, sizeof(boot))) {
        free(previous); free(updated);
        plates_fail(fd, 500, "Cannot record the required printer restart; configuration unchanged"); return;
    }
    int record_length = snprintf(record, sizeof(record), "%s\n%d", boot, disable ? 1 : 0);
    if (record_length < 0 || (size_t)record_length >= sizeof(record) ||
        plates_replace_file(cover_sensor_pending_path, NULL, record, (size_t)record_length, 0644) != 0) {
        free(previous); free(updated);
        plates_fail(fd, 500, "Cannot record the required printer restart; configuration unchanged"); return;
    }
    if (!autosave_backup_path(backup, sizeof(backup)) ||
        plates_replace_file(printer_autosave_path, backup, updated, new_length, autosave_mode()) != 0) {
        if (previous) (void)plates_replace_file(cover_sensor_pending_path, NULL, previous, previous_length, 0644);
        else if (!already_pending) unlink(cover_sensor_pending_path);
        free(previous); free(updated);
        plates_fail(fd, 500, "Cannot write the printer configuration"); return;
    }
    free(previous); free(updated);
    cover_sensor_state(fd, 200);
}

/* Body: RESTART. Reboots the printer to load the staged override. */
static void cover_sensor_restart_response(int fd, mqtt_client *mqtt, const char *body, size_t body_len) {
    while (body_len && isspace((unsigned char)body[body_len - 1])) body_len--;
    if (body_len != 7 || memcmp(body, "RESTART", 7)) {
        plates_fail(fd, 400, "Explicit restart confirmation required"); return;
    }
    if (!cover_sensor_pending()) {
        plates_fail(fd, 409, "No cover sensor change is waiting for a restart"); return;
    }
    if (!cover_sensor_pending_intact()) {
        plates_fail(fd, 409, "The saved cover sensor setting changed after staging; save it again before restarting"); return;
    }
    const char *busy = plates_printer_ready(mqtt);
    if (busy) { plates_fail(fd, 409, busy); return; }
    cover_sensor_restart_requested = 1; plates_mqtt = mqtt;
    reboot_guard = plates_reboot_guard;
    reboot_pending = 1; reboot_launched = 0; reboot_due = recovery_clock() + 2; reboot_error = "none";
    plates_reply(fd, 202, "{\"ok\":true,\"restarting\":true}\n");
}
#endif
