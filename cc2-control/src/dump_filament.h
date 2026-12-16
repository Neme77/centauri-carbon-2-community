/* Main-loop owned. Wait for native motion completion before sampling the sensor again. */
#include "connections/json.h"

enum { DUMP_STEP_MM = 10, DUMP_EXTRA_MM = 3, DUMP_MAX_MM = 300 };
static const char dump_sensor_query[] =
    "{\"id\":203,\"method\":\"objects/query\",\"params\":{\"objects\":{"
    "\"print_stats\":[\"state\",\"machine_sub_status\"],\"extruder\":[\"temperature\"],"
    "\"filament_switch_sensor filament_sensor\":[\"filament_detected\"]}}}\003";

static struct {
    plates_exchange exchange;
    int running, cancelled, pushed, pending, final_push;
    const char *reason;
    char move[384];
} filament_dump = {.exchange = {.fd = -1}, .reason = "none"};

static void dump_finish(const char *reason) {
    plates_exchange_close(&filament_dump.exchange);
    filament_dump.running = 0;
    filament_dump.reason = reason;
}

static const char *dump_gate(const mqtt_client *mqtt, console_state *console) {
    if (atomic_load(&console->emergency_sent)) return "emergency";
    if (!gcode_idle_for_mutation(mqtt) || !strcmp(mqtt->print_state, "paused") ||
        !strcmp(mqtt->print_state, "printing")) return "not_idle";
    int plates_form;
    if (printer_change_refusal("POST", "/api/control", "dump_filament", sizeof("dump_filament") - 1, &plates_form) ||
        atomic_load(&upload_busy) || usb_start_active() || print_watch.state == PRINT_WATCH_WATCHING ||
        plates_background_active() || plates_cal.stage || screws_soak_active() || control_screws_session_active())
        return "busy";
    queue_item *active = queue_find(queue.active_id);
    if (active && !strcmp(active->state, "starting")) return "busy";
    console_snapshot snapshot;
    console_take_snapshot(console, &snapshot);
    return snapshot.busy ? "busy" : NULL;
}

static const char *dump_readback(const char *reply, size_t length, int *detected, double *temperature) {
    ng_json json;
    if (!ng_json_parse(&json, reply, length) || ng_member(&json, 0, "error") >= 0) return "sensor";
    int status = ng_member(&json, ng_member(&json, 0, "result"), "status");
    int print = ng_member(&json, status, "print_stats");
    const char *state = ng_string(&json, print, "state");
    double sub_status;
    if (!state || (strcmp(state, "standby") && strcmp(state, "complete") && strcmp(state, "cancelled")) ||
        (ng_number(&json, print, "machine_sub_status", &sub_status) && sub_status == CC2_STATUS_STOPPING))
        return "not_idle";
    if (!ng_number(&json, ng_member(&json, status, "extruder"), "temperature", temperature) ||
        *temperature < 170) return "cold";
    int sensor = ng_member(&json, status, "filament_switch_sensor filament_sensor");
    return ng_bool(&json, sensor, "filament_detected", detected) ? NULL : "sensor";
}

static void dump_tick(const mqtt_client *mqtt, console_state *console) {
    if (!filament_dump.running) return;

    /* Once any part of a motion request is on the socket, drain its response.
     * Cancel suppresses all later moves and lets an accepted step finish. */
    int moving = filament_dump.pending && filament_dump.exchange.sent;
    const char *gate = dump_gate(mqtt, console);
    if (!moving && (filament_dump.cancelled || gate)) {
        dump_finish(filament_dump.cancelled ? "cancelled" : gate);
        return;
    }
    if (moving && gate) {
        /* Latch a transient unsafe state during motion. */
        filament_dump.reason = gate;
    }

    char *reply = NULL;
    size_t length = 0;
    if (filament_dump.pending) {
        int starting = filament_dump.exchange.fd < 0;
        int result = plates_exchange_step(&filament_dump.exchange, filament_dump.move, &reply, &length);
        if (!result) {
            if (starting) filament_dump.exchange.deadline = monotonic_ms() + 8000;
            return;
        }
        int accepted = result > 0 && nx_reply_ok(reply, length);
        free(reply);
        if (accepted) filament_dump.pushed += filament_dump.pending;
        filament_dump.pending = 0;
        if (filament_dump.cancelled) dump_finish("cancelled");
        else if (strcmp(filament_dump.reason, "none")) dump_finish(filament_dump.reason);
        else if (!accepted) dump_finish("rejected");
        else if (filament_dump.final_push) dump_finish("clear");
        return;
    }

    int result = plates_exchange_step(&filament_dump.exchange, dump_sensor_query, &reply, &length);
    if (!result) return;
    int detected;
    double temperature;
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
    filament_dump.pending = step;
    filament_dump.final_push = !detected;
}

static void dump_response(int fd) {
    char body[160];
    int length = snprintf(body, sizeof(body), "{\"running\":%s,\"pushed_mm\":%d,\"reason\":\"%s\"}\n",
                          filament_dump.running ? "true" : "false", filament_dump.pushed, filament_dump.reason);
    respond(fd, 200, "OK", "application/json; charset=utf-8", body, (size_t)length);
}

static void dump_start_response(int fd, const mqtt_client *mqtt, console_state *console) {
    if (filament_dump.running || dump_gate(mqtt, console)) {
        control_reject(fd, 409, "Filament dump requires an idle printer with no other operation running");
        return;
    }
    filament_dump.running = 1;
    filament_dump.cancelled = filament_dump.pushed = filament_dump.pending = filament_dump.final_push = 0;
    filament_dump.reason = "none";
    dump_response(fd);
}
