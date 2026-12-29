/* Included once by main.c. Settings are local to the printer, never a
 * browser timer. Only configuration changes write to disk. */
#ifndef CC2_AUTO_LIGHT_API_H
#define CC2_AUTO_LIGHT_API_H
static struct light_options light_config;
static const char *light_path = "/opt/usr/cc2-control-light.json";
static int light_storage_bad;

static int light_parse(const char *body, size_t length, struct light_options *out) {
    ng_json doc;
    double idle;
    int start;
    if (length > 160 || !ng_json_parse(&doc, body, length) || doc.v[0].count != 3 ||
        !ng_bool(&doc, 0, "start", &start) || !ng_number(&doc, 0, "idle", &idle) ||
        (idle != 0 && idle != 5 && idle != 10 && idle != 30)) return 0;
    const char *end = ng_string(&doc, 0, "finish");
    if (!end || (strcmp(end, "keep") && strcmp(end, "off") && strcmp(end, "blink"))) return 0;
    *out = (struct light_options){(int)idle, start,
        !strcmp(end, "blink") ? LIGHT_BLINK : !strcmp(end, "off") ? LIGHT_OFF : LIGHT_KEEP};
    return 1;
}

static int light_encode(char *text, size_t capacity, struct light_options opt) {
    return snprintf(text, capacity, "{\"idle\":%d,\"start\":%s,\"finish\":\"%s\"}\n",
        opt.idle_minutes, opt.on_start ? "true" : "false",
        opt.finish == LIGHT_BLINK ? "blink" : opt.finish == LIGHT_OFF ? "off" : "keep");
}

static int light_read(struct light_options *out) {
    *out = (struct light_options){0};
    int fd = open(light_path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return errno == ENOENT;
    struct stat s;
    char text[161];
    int ok = !fstat(fd, &s) && S_ISREG(s.st_mode) && s.st_uid == geteuid() &&
        s.st_nlink == 1 && (s.st_mode & 07777) == 0600 && s.st_size > 0 &&
        s.st_size < (off_t)sizeof text && read(fd, text, sizeof text) == s.st_size &&
        light_parse(text, (size_t)s.st_size, out);
    close(fd);
    return ok;
}

static int light_save(struct light_options next) {
    struct light_options cur;
    if (!light_read(&cur) || cur.idle_minutes != light_config.idle_minutes ||
        cur.on_start != light_config.on_start || cur.finish != light_config.finish) return 0;
    char tmp[600], text[96];
    int n = light_encode(text, sizeof text, next);
    if (n <= 0 || n >= (int)sizeof text ||
        snprintf(tmp, sizeof tmp, "%s.XXXXXX", light_path) >= (int)sizeof tmp) return 0;
    int fd = mkstemp(tmp);
    if (fd < 0) return 0;
    int ok = !fchmod(fd, 0600) && write(fd, text, (size_t)n) == n && !fsync(fd);
    if (close(fd)) ok = 0;
    if (!ok || rename(tmp, light_path)) {
        unlink(tmp);
        return 0;
    }
    light_config = next;
    light_state = (struct light_policy){0};
    return 1;
}

static void light_response(int fd, const char *request, const char *body, size_t len, const mqtt_client *m) {
    if (light_storage_bad) {
        app_update_fail(fd, 503, "Automatic light settings unavailable");
        return;
    }
    if (body) {
        if (!app_update_authorized(request, m)) {
            app_update_fail(fd, 401, "LAN code confirmation required or temporarily locked");
            return;
        }
        struct light_options next;
        if (!light_parse(body, len, &next)) {
            app_update_fail(fd, 400, "Invalid automatic light settings");
            return;
        }
        if (!light_save(next)) {
            app_update_fail(fd, 507, "Could not save automatic light settings");
            return;
        }
    }
    char text[96];
    int n = light_encode(text, sizeof text, light_config);
    respond(fd, 200, "OK", "application/json", text, (size_t)n);
}

static int light_observe(const mqtt_client *m, console_state *console, long long now,
                         struct light_sample *s) {
    time_t wall = time(NULL);
    if (!mqtt_job_session_live(m, wall) || !mqtt_recent(m->last_message, wall) ||
        !m->have_machine_status || !m->motion_status_at || m->fd < 0 || mqtt_stopping(m) ||
        telemetry.stop_report.status == CC2_STATUS_STOPPING ||
        !uds_fresh(&telemetry) || !telemetry.have_light || !telemetry.light_binary ||
        recovery_available() || reboot_pending || first_run_restart_requested ||
        maintenance_barrier_active() || atomic_load(&app_update_busy) || app_update_child > 0 ||
        dump_blocks_motion() || rfid.child || rn_blocks()) return 0;

    s->native = pe_parse(uds_print_state(&telemetry));
    s->status = mqtt_effective_status(m);
    /* Some machine-status frames precede the first print_status delta.
     * Starting still requires an independent native printing transition. */
    if (m->job_state_current) s->reported = pe_parse(m->print_state);
    else if (s->status == 2) s->reported = PE_PRINTING;
    else if (s->status == 1 && !mqtt_job_state_active(m, wall)) s->reported = PE_IDLE;
    else return 0;
    if (s->native == PE_UNKNOWN || s->reported == PE_UNKNOWN) return 0;
    s->on = telemetry.light;
    s->changes = telemetry.light_changes;
    s->native_session = telemetry.connections;
    s->mqtt_session = m->mqtt_connections;
    s->registration = m->registration_recoveries;
    s->reply = m->light_reply_id;
    s->error = m->light_error;

    double nozzle = 0, bed = 0, speed = 0, sub = 0;
    int targets = uds_value(&telemetry, U_EG, &nozzle) && uds_value(&telemetry, U_BG, &bed);
    int measured = uds_value(&telemetry, U_LIVE_SPEED, &speed);
    int settled = uds_value(&telemetry, U_MACHINE_SUB_STATUS, &sub) && cc2_stop_settled(sub) &&
        (!m->have_sub_status || cc2_stop_settled(mqtt_effective_sub_status(m)));
    s->active = s->status != 1 || pe_active(s->reported) || pe_active(s->native) ||
        (targets && (nozzle > 0 || bed > 0)) ||
        (measured && speed > 0) || plates_cal.stage;
    s->idle = s->status == 1 && (s->native == PE_IDLE || s->native == PE_DONE) &&
        (s->reported == PE_IDLE || s->reported == PE_DONE) && !mqtt_job_state_active(m, wall) &&
        m->have_extruder_target && m->have_bed_target && m->extruder_target == 0 && m->bed_target == 0 &&
        targets && nozzle == 0 && bed == 0 && measured && speed == 0 && settled &&
        app_update_local_idle(console) && !ncal_wait && !nx_active() && !plates_cal.stage &&
        !plates_late_active() && !screws_soak_active() && !control_screws_session_active() &&
        !control_screws_measuring() && !control_screws_heaters_off_pending() &&
        !z_offset_pending && runout.x.fd < 0 && !usb_start_active() && !queue.active_id &&
        !(queue.complete_ms && !strcmp(queue.after, "auto")) &&
        print_watch.state != PRINT_WATCH_WATCHING && now >= analysis_start_until;
    return 1;
}

static void auto_light_tick(mqtt_client *m, console_state *console) {
    if (!light_config.idle_minutes && !light_config.on_start && !light_config.finish) return;
    long long now = monotonic_ms();
    if (now >= light_state.observed && light_state.observed && now - light_state.observed < 200) return;
    struct light_sample sample = {0};
    if (!now || !light_observe(m, console, now, &sample)) {
        light_gap(&light_state);
        return;
    }
    /* Let both readers finish queued messages before consuming a transition. */
    struct pollfd fds[] = {{m->fd, POLLIN, 0}, {telemetry.fd, POLLIN, 0}};
    if (m->input_len || m->large || m->discard_remaining || telemetry.used || poll(fds, 2, 0) != 0) {
        if (!sample.idle) {
            light_state.idle_since = 0;
            if (light_state.edges) light_cancel(&light_state);
        }
        return;
    }
    int power = light_decide(&light_state, light_config, sample, now);
    if (power < 0) return;

    /* Only check full change admission for a due command. Never overtake
     * queued or partial telemetry. Recheck after the admission work. */
    struct light_sample live = {0};
    if (printer_change_blocked() || !app_update_local_idle(console) ||
        !light_observe(m, console, monotonic_ms(), &live) ||
        ((!power || light_state.edges) && !live.idle) || poll(fds, 2, 0) != 0) {
        light_cancel(&light_state);
        return;
    }
    unsigned long id = mqtt_begin_light(m, power);
    if (!id) {
        light_cancel(&light_state);
        return;
    }
    light_state.off_until = power ? 0 : now + 4000;
    if (light_state.edges) {
        light_state.pending = id;
        light_state.sent_at = now;
        light_state.target = power;
    }
}
#endif
