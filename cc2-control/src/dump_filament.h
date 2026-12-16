/* Main-loop owned. Wait for native motion completion before sampling the sensor again. */
#include "connections/json.h"

enum { DUMP_STEP_MM = 10, DUMP_EXTRA_MM = 3, DUMP_MAX_MM = 300, DUMP_OWNER_MS = 4500, DUMP_READ_MS = 2000, DUMP_BARRIER_ATTEMPTS = 3 };
static const char dump_barrier[] =
    "{\"id\":204,\"method\":\"gcode/script\",\"params\":{\"script\":\"M400\"}}\003";
static const char dump_sensor_query[] =
    "{\"id\":203,\"method\":\"objects/query\",\"params\":{\"objects\":{"
    "\"print_stats\":[\"state\",\"machine_sub_status\"],\"extruder\":[\"temperature\"],"
    "\"gcode_move\":[\"speed_factor\",\"extrude_factor\"],"
    "\"filament_switch_sensor filament_sensor\":[\"filament_detected\"]}}}\003";

static struct {
    plates_exchange exchange;
    int running, cancelled, pushed, pending, final_push, awaiting_completion, owner_ready;
    long long owner_until, retry_barrier_at, read_deadline;
    unsigned long query_disconnects;
    int barrier_failures, motion_armed;
    struct timespec query_started;
    unsigned long generation;
    const char *reason;
    char owner[48];
    char move[384];
} filament_dump = {.exchange = {.fd = -1}, .reason = "none"};

/* Store the kernel boot ID so an interrupted move survives an app restart,
 * even on firmware where /tmp contents survive a reboot. */
static char dump_marker_path[64];
enum { DUMP_BOOT_ID_LENGTH = 37 }; /* UUID and newline. */

static int dump_boot_id_valid(const char *id) {
    for (int i = 0; i < DUMP_BOOT_ID_LENGTH - 1; i++) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (id[i] != '-') return 0;
        } else if (!id[i] || !strchr("0123456789abcdef", id[i])) return 0;
    }
    return id[DUMP_BOOT_ID_LENGTH - 1] == '\n';
}

static int dump_read_boot_id(char id[DUMP_BOOT_ID_LENGTH]) {
    int fd = open("/proc/sys/kernel/random/boot_id", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    ssize_t n = read(fd, id, DUMP_BOOT_ID_LENGTH);
    close(fd);
    return n == DUMP_BOOT_ID_LENGTH && dump_boot_id_valid(id);
}

static void dump_restore(void) {
    int fd = open(dump_marker_path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0 && errno == ENOENT) return;
    if (fd >= 0) {
        char stored[DUMP_BOOT_ID_LENGTH + 1], current[DUMP_BOOT_ID_LENGTH];
        ssize_t n = read(fd, stored, sizeof(stored));
        close(fd);
        if (n == DUMP_BOOT_ID_LENGTH && dump_boot_id_valid(stored) &&
            dump_read_boot_id(current) && memcmp(stored, current, sizeof(current))) {
            (void)unlink(dump_marker_path);
            return;
        }
    }
    /* Retain the gate for unreadable, incomplete and legacy empty markers. */
    filament_dump.motion_armed = 1;
    filament_dump.reason = "rejected";
    dump_recovery_required = 1;
}

static int dump_blocks_motion(void) {
    return filament_dump.running || dump_recovery_required;
}

static int dump_arm_motion(void) {
    if (filament_dump.motion_armed || !dump_marker_path[0]) return 1;
    char boot_id[DUMP_BOOT_ID_LENGTH];
    if (!dump_read_boot_id(boot_id)) return 0;
    int fd = open(dump_marker_path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) {
        if (errno == EEXIST) dump_restore();
        return 0;
    }
    ssize_t n = write(fd, boot_id, sizeof(boot_id));
    int closed = close(fd);
    if (n != sizeof(boot_id) || closed != 0) {
        if (unlink(dump_marker_path) != 0 && errno != ENOENT) dump_restore();
        return 0;
    }
    filament_dump.motion_armed = 1;
    return 1;
}

static void dump_disarm_motion(void) {
    if (filament_dump.motion_armed && unlink(dump_marker_path) != 0 && errno != ENOENT) {
        dump_recovery_required = 1;
        return;
    }
    filament_dump.motion_armed = 0;
    dump_recovery_required = 0;
}

static void dump_finish(const char *reason) {
    plates_exchange_close(&filament_dump.exchange);
    filament_dump.running = 0;
    filament_dump.awaiting_completion = 0;
    filament_dump.reason = reason;
    dump_disarm_motion();
}

static const char *dump_gate(const mqtt_client *mqtt, console_state *console) {
    if (atomic_load(&console->emergency_sent)) return "emergency";
    if (!gcode_idle_for_mutation(mqtt) || !strcmp(mqtt->print_state, "paused") ||
        !strcmp(mqtt->print_state, "printing")) return "not_idle";
    int plates_form;
    if (printer_change_refusal("POST", "/api/control", "dump_filament", sizeof("dump_filament") - 1, &plates_form) ||
        atomic_load(&upload_busy) || usb_start_active() || print_watch.state == PRINT_WATCH_WATCHING ||
        plates_background_active() || plates_cal.stage || runout.stage == RO_RUNNING || screws_soak_active() || control_screws_session_active())
        return "busy";
    queue_item *active = queue_find(queue.active_id);
    if (active && !strcmp(active->state, "starting")) return "busy";
    console_snapshot snapshot;
    console_take_snapshot(console, &snapshot);
    return snapshot.busy ? "busy" : NULL;
}

static int dump_native_idle(const char *state) {
    return !strcmp(state, "standby") || !strcmp(state, "complete") || !strcmp(state, "cancelled");
}

static int dump_native_updated(enum uds_field field) {
    return cc2_report_after(telemetry.motion_value_at[field], filament_dump.query_started);
}

static const char *dump_native_gate(void) {
    if ((cc2_report_after(telemetry.print_state_at, filament_dump.query_started) &&
         !dump_native_idle(telemetry.print_state)) ||
        (dump_native_updated(U_MACHINE_SUB_STATUS) && !cc2_stop_settled(telemetry.values[U_MACHINE_SUB_STATUS])))
        return "not_idle";
    if (dump_native_updated(U_ET) && telemetry.values[U_ET] < 170) return "cold";
    if ((dump_native_updated(U_SPEED_FACTOR) && telemetry.values[U_SPEED_FACTOR] != 1) ||
        (dump_native_updated(U_FLOW_FACTOR) && telemetry.values[U_FLOW_FACTOR] != 1))
        return "rejected";
    return NULL;
}

static const char *dump_readback(const char *reply, size_t length, int *detected, double *temperature) {
    ng_json json;
    if (!ng_json_parse(&json, reply, length) || ng_member(&json, 0, "error") >= 0) return "sensor";
    int status = ng_member(&json, ng_member(&json, 0, "result"), "status");
    int print = ng_member(&json, status, "print_stats");
    const char *state = ng_string(&json, print, "state");
    double sub_status;
    if (!state || !dump_native_idle(state) ||
        !ng_number(&json, print, "machine_sub_status", &sub_status) || !cc2_stop_settled(sub_status))
        return "not_idle";
    if (!ng_number(&json, ng_member(&json, status, "extruder"), "temperature", temperature) ||
        *temperature < 170) return "cold";
    int sensor = ng_member(&json, status, "filament_switch_sensor filament_sensor");
    if (!ng_bool(&json, sensor, "filament_detected", detected)) return "sensor";
    int motion = ng_member(&json, status, "gcode_move");
    double speed, flow;
    if (!ng_number(&json, motion, "speed_factor", &speed) || speed != 1 ||
        !ng_number(&json, motion, "extrude_factor", &flow) || flow != 1) return "rejected";
    return NULL;
}

static int dump_completed(const char *reply, size_t length) {
    ng_json json;
    if (!ng_json_parse(&json, reply, length) || ng_member(&json, 0, "error") >= 0) return 0;
    int result = ng_member(&json, 0, "result");
    double id;
    return result >= 0 && json.v[result].type == '{' && ng_number(&json, 0, "id", &id) && id == 204;
}

static void dump_tick(mqtt_client *mqtt, console_state *console) {
    if (!filament_dump.running && !filament_dump.awaiting_completion) return;

    long long now = monotonic_ms();
    if (now >= filament_dump.owner_until) filament_dump.cancelled = 1;

    char *reply = NULL;
    size_t length = 0;
    if (filament_dump.awaiting_completion) {
        if (dump_recovery_required && reboot_pending) return;
        if (now < filament_dump.retry_barrier_at) return;
        int starting = filament_dump.exchange.fd < 0;
        int result = plates_exchange_step(&filament_dump.exchange, dump_barrier, &reply, &length);
        if (!result) {
            if (starting) filament_dump.exchange.deadline = now + 8000;
            return;
        }
        int complete = result > 0 && dump_completed(reply, length);
        free(reply);
        if (complete) {
            dump_finish(filament_dump.cancelled ? "cancelled" : filament_dump.reason);
        } else if (++filament_dump.barrier_failures >= DUMP_BARRIER_ATTEMPTS) {
            filament_dump.running = 0;
            filament_dump.awaiting_completion = 0;
            dump_recovery_required = 1;
        } else {
            filament_dump.retry_barrier_at = now + 1000;
        }
        return;
    }

    /* Only a complete ETX-terminated frame can start motion. Revalidate a
     * queued or partially written step before sending any more bytes. */
    int moving = filament_dump.pending && filament_dump.exchange.sent == strlen(filament_dump.move);
    int drained = 1;
    if (filament_dump.pending) {
        drained = uds_process(&telemetry);
        uds_motion_light(&telemetry, mqtt);
        now = monotonic_ms();
        if (now >= filament_dump.owner_until) filament_dump.cancelled = 1;
    }
    const char *gate = dump_gate(mqtt, console);
    if (!gate && filament_dump.pending) gate = dump_native_gate();
    if (!moving && (filament_dump.cancelled || gate)) {
        dump_finish(filament_dump.cancelled ? "cancelled" : gate);
        return;
    }
    if (filament_dump.pending && !moving) {
        if (drained < 0 || telemetry.disconnects != filament_dump.query_disconnects ||
            now >= filament_dump.read_deadline) {
            dump_finish("sensor");
            return;
        }
        if (!drained) return;
    }
    if (moving && gate) {
        /* Latch a transient unsafe state during motion. */
        filament_dump.reason = gate;
    }

    if (!filament_dump.owner_ready) return;
    if (filament_dump.pending) {
        int starting = filament_dump.exchange.fd < 0;
        if (!dump_arm_motion()) {
            filament_dump.running = 0;
            filament_dump.reason = "rejected";
            return;
        }
        int result = plates_exchange_step_outcome(&filament_dump.exchange, filament_dump.move, &reply, &length);
        if (!result) {
            if (starting) filament_dump.exchange.deadline = now + 8000;
            return;
        }
        int accepted = result > 0 && dump_completed(reply, length);
        free(reply);
        if (accepted) filament_dump.pushed += filament_dump.pending;
        filament_dump.pending = 0;
        if (!accepted && (result > 0 || result == PLATES_EXCHANGE_UNCONFIRMED)) {
            /* Even an error reply may follow G1 and precede the script's M400. */
            filament_dump.awaiting_completion = 1;
            filament_dump.barrier_failures = 0;
            filament_dump.retry_barrier_at = now;
            if (!strcmp(filament_dump.reason, "none")) filament_dump.reason = "rejected";
            return;
        }
        dump_disarm_motion();
        if (dump_recovery_required) {
            filament_dump.running = 0;
            return;
        }
        if (filament_dump.cancelled) dump_finish("cancelled");
        else if (strcmp(filament_dump.reason, "none")) dump_finish(filament_dump.reason);
        else if (!accepted) dump_finish("rejected");
        else if (filament_dump.final_push) dump_finish("clear");
        return;
    }

    if (filament_dump.exchange.fd < 0) {
        clock_gettime(CLOCK_MONOTONIC, &filament_dump.query_started);
        filament_dump.query_disconnects = telemetry.disconnects;
    }
    int result = plates_exchange_step(&filament_dump.exchange, dump_sensor_query, &reply, &length);
    if (!result) return;
    int detected = 0;
    double temperature = 0;
    const char *reason = result > 0 ? dump_readback(reply, length, &detected, &temperature) : "sensor";
    free(reply);
    if (reason) { dump_finish(reason); return; }

    int remaining = DUMP_MAX_MM - filament_dump.pushed;
    if (!detected && (!filament_dump.pushed || !remaining)) { dump_finish("clear"); return; }
    if (!remaining) { dump_finish("limit"); return; }

    int step = detected ? DUMP_STEP_MM : DUMP_EXTRA_MM;
    if (step > remaining) step = remaining;
    mqtt_client checked = *mqtt;
    checked.have_extruder_temp = 1;
    checked.extruder_temp = temperature;
    char action[24], script[160], rejection[128], escaped[240];
    snprintf(action, sizeof(action), "extrude:%d", step);
    if (!control_check_script(action, &checked, script, sizeof(script), rejection, sizeof(rejection))) {
        dump_finish("not_idle");
        return;
    }
    if (console_escape_json(escaped, sizeof(escaped), script) != 0) {
        dump_finish("rejected");
        return;
    }
    snprintf(filament_dump.move, sizeof(filament_dump.move),
             "{\"id\":204,\"method\":\"gcode/script\",\"params\":{\"script\":\"%s\\nM400\"}}\003", escaped);
    filament_dump.read_deadline = now + DUMP_READ_MS;
    filament_dump.pending = step;
    filament_dump.final_push = !detected;
}

static void dump_response(int fd, int include_owner) {
    char body[256], owner[64] = "";
    if (include_owner) snprintf(owner, sizeof(owner), ",\"owner\":\"%s\"", filament_dump.owner);
    int length = snprintf(body, sizeof(body),
                          "{\"running\":%s,\"pushed_mm\":%d,\"reason\":\"%s\",\"awaiting_completion\":%s%s}\n",
                          filament_dump.running ? "true" : "false", filament_dump.pushed,
                          dump_recovery_required ? "recovery" :
                          filament_dump.awaiting_completion ? "none" : filament_dump.reason,
                          filament_dump.awaiting_completion ? "true" : "false", owner);
    respond(fd, 200, "OK", "application/json; charset=utf-8", body, (size_t)length);
}

static int dump_owner_request(int fd, const char *body, size_t length) {
    const char heartbeat[] = "dump_filament:heartbeat:";
    const char cancel[] = "dump_filament:cancel:";
    int cancel_request = length >= sizeof(cancel) - 1 && !memcmp(body, cancel, sizeof(cancel) - 1);
    if (!cancel_request && (length < sizeof(heartbeat) - 1 || memcmp(body, heartbeat, sizeof(heartbeat) - 1)))
        return 0;
    size_t prefix = cancel_request ? sizeof(cancel) - 1 : sizeof(heartbeat) - 1;
    size_t owner_len = strlen(filament_dump.owner);
    long long now = monotonic_ms();
    if (!owner_len || length - prefix != owner_len || memcmp(body + prefix, filament_dump.owner, owner_len) ||
        (!cancel_request && (!filament_dump.running || filament_dump.cancelled || now >= filament_dump.owner_until))) {
        control_reject(fd, 409, "Filament dump owner has expired or changed");
    } else {
        if (cancel_request) filament_dump.cancelled = 1;
        else {
            filament_dump.owner_ready = 1;
            filament_dump.owner_until = now + DUMP_OWNER_MS;
        }
        dump_response(fd, 0);
    }
    return 1;
}

static void dump_start_response(int fd, const mqtt_client *mqtt, console_state *console) {
    if (dump_blocks_motion() || dump_gate(mqtt, console)) {
        control_reject(fd, 409, "Filament dump requires an idle printer with no other operation running");
        return;
    }
    filament_dump.running = 1;
    filament_dump.cancelled = filament_dump.pushed = filament_dump.pending = filament_dump.final_push = 0;
    filament_dump.reason = "none";
    filament_dump.owner_ready = 0;
    filament_dump.owner_until = monotonic_ms() + DUMP_OWNER_MS;
    snprintf(filament_dump.owner, sizeof(filament_dump.owner), "%s-%lu", console->instance, ++filament_dump.generation);
    dump_response(fd, 1);
}

static void dump_retry_response(int fd) {
    if (!dump_recovery_required || filament_dump.awaiting_completion || reboot_pending) {
        control_reject(fd, 409, "No filament dump completion check is available");
        return;
    }
    /* A deliberate retry checks completion once without authorizing extrusion. */
    filament_dump.barrier_failures = DUMP_BARRIER_ATTEMPTS - 1;
    filament_dump.retry_barrier_at = monotonic_ms();
    filament_dump.awaiting_completion = 1;
    dump_response(fd, 0);
}

static void dump_recovery_heaters_off(int fd, console_state *console) {
    char reason[128];
    if (console_start(console, "TURN_OFF_HEATERS", reason, sizeof(reason))) {
        control_reject(fd, 409, reason);
        return;
    }
    const char reply[] = "{\"accepted\":true}\n";
    respond(fd, 202, "Accepted", "application/json; charset=utf-8", reply, sizeof(reply) - 1);
}
