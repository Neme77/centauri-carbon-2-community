#define main cc2_original_main
#include "../src/main.c"
#undef main
#include <assert.h>

static mqtt_client machine;
static console_state console;
static char owner[48], native_socket[108];
static char native_dir[] = "/tmp/cc2-dump-test.XXXXXX";
static int moves, clear_after, cold_after, reject, omit_sensor, native_stopping;

static int exchange(const char *query, char **reply, size_t *length) {
    char response[384];
    if (strstr(query, "\"script\":\"M400\"")) {
        strcpy(response, "{\"id\":204,\"result\":{}}");
    } else if (strstr(query, "gcode/script")) {
        assert(strstr(query, "\\nM83\\nG1 E"));
        assert(strstr(query, " F300\\nRESTORE_GCODE_STATE NAME=CC2_CONTROL_EXTRUDE\\nM400"));
        assert(strstr(query, moves < clear_after ? "E10.00" : "E3.00"));
        ++moves;
        strcpy(response, reject ? "{\"id\":204,\"error\":{}}" : "{\"id\":204,\"result\":{}}");
    } else {
        assert(strcmp(query, dump_sensor_query) == 0);
        snprintf(response, sizeof(response),
                 "{\"id\":203,\"result\":{\"status\":{\"print_stats\":{\"state\":\"standby\","
                 "\"machine_sub_status\":%d},\"extruder\":{\"temperature\":%d},"
                 "\"gcode_move\":{\"speed_factor\":1,\"extrude_factor\":1},"
                 "\"filament_switch_sensor filament_sensor\":{%s}}}}",
                 native_stopping ? 2503 : 0, moves >= cold_after ? 169 : 170,
                 omit_sensor ? "" : moves < clear_after ? "\"filament_detected\":true" : "\"filament_detected\":false");
    }
    *reply = strdup(response);
    assert(*reply);
    *length = strlen(response);
    return 0;
}

static void control_http_pair(int pair[2]) {
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    assert(listener >= 0 && !bind(listener, (struct sockaddr *)&addr, sizeof(addr)) && !listen(listener, 1));
    socklen_t size = sizeof(addr);
    assert(!getsockname(listener, (struct sockaddr *)&addr, &size));
    service_http_port = ntohs(addr.sin_port);
    pair[1] = socket(AF_INET, SOCK_STREAM, 0);
    assert(pair[1] >= 0 && !connect(pair[1], (struct sockaddr *)&addr, sizeof(addr)));
    pair[0] = accept(listener, NULL, NULL);
    assert(pair[0] >= 0);
    close(listener);
}

static long long request_control_http(const char *method, const char *path, const char *headers,
                                      const char *command, const char *expected) {
    char request[512], response[512];
    int pair[2];
    control_http_pair(pair);
    int len = snprintf(request, sizeof(request),
                       "%s %s HTTP/1.1\r\nHost: localhost:%d\r\nX-CC2-Request: 1\r\n%s\r\n%s",
                       method, path, service_http_port, headers, command);
    long long deadline=0;
    int result=dispatch_client(pair[0],request,(size_t)len,".",&machine,&console,&deadline);
    if(result==HTTP_DEFER_MOTION){
        while(!motion_wait_finished(deadline,&machine,&console)){
            struct pollfd sources[]={{machine.fd,POLLIN,0},{telemetry.fd,POLLIN,0}};
            int remaining=(int)(deadline-monotonic_ms());
            if(remaining<=0)break;
            assert(poll(sources,2,remaining)>=0);
            if(sources[0].revents)assert(!mqtt_process(&machine));
            if(sources[1].revents)uds_process(&telemetry);
            uds_motion_light(&telemetry,&machine);
        }
        assert(!dispatch_client(pair[0],request,(size_t)len,".",&machine,&console,&deadline));
    }else assert(!result);
    close(pair[0]);
    int got = read(pair[1], response, sizeof(response) - 1);
    assert(got > 0);
    response[got] = 0;
    if (!strstr(response, expected)) fprintf(stderr, "%s: %s", command, response);
    assert(strstr(response, expected));
    if (!strcmp(expected,"Job state unknown") || !strcmp(expected,"motion_refreshing"))
        assert(strstr(response,"409 Conflict"));
    if (!strcmp(command, "dump_filament")) {
        const char *token = strstr(response, "\"owner\":\"");
        if (token) assert(sscanf(token, "\"owner\":\"%47[^\"]", owner) == 1);
    }
    close(pair[1]);
    return deadline;
}

static void request_action(const char *path, const char *command, const char *expected) {
    request_control_http("POST",path,"",command,expected);
}

static void action(const char *command, const char *expected) {
    request_action("/api/control", command, expected);
}

static void owner_action(const char *verb, const char *token, const char *expected) {
    char command[96];
    snprintf(command, sizeof(command), "dump_filament:%s:%s", verb, token);
    action(command, expected);
}

static void start_without_heartbeat(int sensor_clear_after) {
    moves = reject = omit_sensor = native_stopping = 0;
    clear_after = sensor_clear_after;
    cold_after = 999;
    machine.machine_status = 1;
    machine.last_message = time(NULL);
    owner[0] = 0;
    action("dump_filament", "200 OK");
}

static void start(int sensor_clear_after) {
    start_without_heartbeat(sensor_clear_after);
    if (owner[0]) owner_action("heartbeat", owner, "200 OK");
}

static void finish(const char *reason, int pushed) {
    for (int i = 0; i < 100 && filament_dump.running; i++) dump_tick(&machine, &console);
    assert(!filament_dump.running);
    if(strcmp(filament_dump.reason,reason))
        fprintf(stderr,"Dump stopped with %s after %d mm, expected %s after %d mm\n",
                filament_dump.reason,filament_dump.pushed,reason,pushed);
    assert(strcmp(filament_dump.reason, reason) == 0);
    assert(filament_dump.pushed == pushed);
}

static const char hot_occupied[] =
    "{\"id\":203,\"result\":{\"status\":{\"print_stats\":{\"state\":\"standby\",\"machine_sub_status\":0},"
    "\"extruder\":{\"temperature\":190},\"gcode_move\":{\"speed_factor\":1,\"extrude_factor\":1},"
    "\"filament_switch_sensor filament_sensor\":{\"filament_detected\":true}}}}\003";

static int native_listener(void) {
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    assert(mkdtemp(native_dir));
    snprintf(native_socket, sizeof(native_socket), "%s/native.sock", native_dir);
    snprintf(address.sun_path, sizeof(address.sun_path), "%s", native_socket);
    object_query_path = native_socket;
    int listener = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0);
    assert(listener >= 0);
    assert(!bind(listener, (struct sockaddr *)&address, sizeof(address)));
    assert(!listen(listener, 4));
    plates_uds = uds_query_json;
    return listener;
}

static int native_request(int listener, const char *expected, char *request, size_t cap) {
    int fd = accept4(listener, NULL, NULL, SOCK_NONBLOCK);
    assert(fd >= 0);
    ssize_t n = recv(fd, request, cap - 1, 0);
    assert(n > 0);
    request[n] = 0;
    assert(request[n - 1] == 3 && strstr(request, expected));
    return fd;
}

static void native_reply(int fd, const char *reply) {
    assert(send(fd, reply, strlen(reply), MSG_NOSIGNAL) == (ssize_t)strlen(reply));
}

static void queue_step(int listener, const char *reply) {
    char request[512];
    dump_tick(&machine, &console);
    int sensor = native_request(listener, "objects/query", request, sizeof(request));
    native_reply(sensor, reply);
    close(sensor);
    dump_tick(&machine, &console);
}

static void newer_native_pause(int listener) {
    start(999);
    queue_step(listener, hot_occupied);
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, pair));
    telemetry.fd = pair[0];
    native_reply(pair[1], "{\"id\":11,\"result\":{\"eventtime\":1,\"status\":{"
                         "\"print_stats\":{\"state\":\"paused\"},\"extruder\":{\"temperature\":165}}}}\003");
    assert(machine.machine_status == 1 && !machine.print_state[0]);
    dump_tick(&machine, &console);
    assert(accept(listener, NULL, NULL) == -1 && errno == EAGAIN);
    assert(!filament_dump.running && !strcmp(filament_dump.reason, "not_idle"));
    close(pair[1]);
    uds_close(&telemetry);
}


static void native_backlog_pause(int listener) {
    uds_init(&telemetry);
    start(999);
    queue_step(listener, hot_occupied);
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, pair));
    telemetry.fd = pair[0];
    char padding[7800], frame[8000];
    memset(padding, 'x', sizeof(padding) - 1);
    padding[sizeof(padding) - 1] = 0;
    snprintf(frame, sizeof(frame),
             "{\"method\":\"cc2_status\",\"params\":{\"eventtime\":1,\"status\":{\"padding\":\"%s\"}}}\003",
             padding);
    for (int i = 0; i < 5; i++) native_reply(pair[1], frame);
    native_reply(pair[1], "{\"method\":\"cc2_status\",\"params\":{\"eventtime\":2,\"status\":{"
                         "\"print_stats\":{\"state\":\"paused\"},\"extruder\":{\"temperature\":165}}}}\003");
    uds_process(&telemetry); /* Regular main-loop read before the pre-send read. */
    dump_tick(&machine, &console);
    assert(accept(listener, NULL, NULL) == -1 && errno == EAGAIN);
    assert(filament_dump.running && telemetry.messages == 4);
    uds_process(&telemetry);
    dump_tick(&machine, &console);
    assert(accept(listener, NULL, NULL) == -1 && errno == EAGAIN);
    assert(!filament_dump.running && !strcmp(filament_dump.reason, "not_idle"));
    close(pair[1]);
    uds_close(&telemetry);
}

static void incomplete_native_frame_deadline(int listener) {
    start(999);
    queue_step(listener, hot_occupied);
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, pair));
    telemetry.fd = pair[0];
    native_reply(pair[1], "{\"method\":\"cc2_status\",");
    dump_tick(&machine, &console);
    assert(filament_dump.running && telemetry.used);
    assert(accept(listener, NULL, NULL) == -1 && errno == EAGAIN);
    struct timespec wait = {.tv_sec = 2, .tv_nsec = 100000000};
    assert(!nanosleep(&wait, NULL));
    dump_tick(&machine, &console);
    assert(!filament_dump.running && !strcmp(filament_dump.reason, "sensor"));
    assert(accept(listener, NULL, NULL) == -1 && errno == EAGAIN);
    close(pair[1]);
    uds_close(&telemetry);
}

static void reject_nonunit_overrides(int listener) {
    const char *factors[] = {
        "\"speed_factor\":1,\"extrude_factor\":1.5",
        "\"speed_factor\":1.7,\"extrude_factor\":1",
        "\"speed_factor\":1",
    };
    for (size_t i = 0; i < sizeof(factors) / sizeof(factors[0]); i++) {
        start(999);
        char reply[360];
        snprintf(reply, sizeof(reply), "{\"id\":203,\"result\":{\"status\":{\"print_stats\":{\"state\":\"standby\","
                 "\"machine_sub_status\":0},\"extruder\":{\"temperature\":190},\"gcode_move\":{%s},"
                 "\"filament_switch_sensor filament_sensor\":{\"filament_detected\":true}}}}\003", factors[i]);
        queue_step(listener, reply);
        dump_tick(&machine, &console);
        assert(accept(listener, NULL, NULL) == -1 && errno == EAGAIN);
        assert(!filament_dump.running && !strcmp(filament_dump.reason, "rejected"));
    }
}

static void owner_heartbeat_expiry(int listener) {
    start_without_heartbeat(999);
    dump_tick(&machine, &console);
    assert(accept(listener, NULL, NULL) == -1 && errno == EAGAIN);
    assert(owner[0]);
    owner_action("heartbeat", owner, "200 OK");
    char previous[48];
    snprintf(previous, sizeof(previous), "%s", owner);
    queue_step(listener, hot_occupied);
    if (owner[0]) owner_action("heartbeat", "different-run", "409 Conflict");
    struct timespec wait = {.tv_sec = 5};
    assert(!nanosleep(&wait, NULL));
    dump_tick(&machine, &console);
    assert(accept(listener, NULL, NULL) == -1 && errno == EAGAIN);
    assert(!filament_dump.running && !strcmp(filament_dump.reason, "cancelled"));
    start(999);
    owner_action("heartbeat", previous, "409 Conflict");
    owner_action("cancel", previous, "409 Conflict");
    action("dump_filament:cancel", "200 OK");
    finish("cancelled", 0);
}

static void reject_unsettled_sub_status(int listener) {
    const char *fields[] = {"", ",\"machine_sub_status\":\"0\"", ",\"machine_sub_status\":0.5",
                            ",\"machine_sub_status\":2502", ",\"machine_sub_status\":2503"};
    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
        start(999);
        char reply[360];
        snprintf(reply, sizeof(reply), "{\"id\":203,\"result\":{\"status\":{\"print_stats\":{\"state\":\"cancelled\"%s},"
                 "\"extruder\":{\"temperature\":190},"
                 "\"filament_switch_sensor filament_sensor\":{\"filament_detected\":true}}}}\003", fields[i]);
        queue_step(listener, reply);
        dump_tick(&machine, &console);
        assert(accept(listener, NULL, NULL) == -1 && errno == EAGAIN);
        assert(!filament_dump.running && !strcmp(filament_dump.reason, "not_idle"));
    }
}

static void delayed_move_cancel(int listener) {
    start(999);
    queue_step(listener, hot_occupied);
    dump_tick(&machine, &console);
    char request[512];
    int move = native_request(listener, "G1 E10.00 F300", request, sizeof(request));
    action("dump_filament:cancel", "200 OK");
    action("extrude:10", "409 Conflict");
    /* The firmware accepted the full request and withheld its reply past the deadline. */
    filament_dump.exchange.deadline = monotonic_ms() - 1;
    dump_tick(&machine, &console);
    assert(filament_dump.running);
    action("dump_filament:cancel", "\"awaiting_completion\":true");
    action("extrude:10", "409 Conflict");
    close(move);
    dump_tick(&machine, &console);
    int barrier = native_request(listener, "\"script\":\"M400\"", request, sizeof(request));
    action("extrude:10", "409 Conflict");
    native_reply(barrier, "{\"id\":204,\"result\":{}}\003");
    close(barrier);
    finish("cancelled", 0);
    assert(accept(listener, NULL, NULL) == -1 && errno == EAGAIN);
}


static unsigned reboot_calls;
static pid_t failed_reboot(void) { reboot_calls++; return -1; }

static void persistent_barrier_failure(int listener) {
    snprintf(console.socket_path, sizeof(console.socket_path), "%s", native_socket);
    start(999);
    queue_step(listener, hot_occupied);
    dump_tick(&machine, &console);
    char request[512];
    close(native_request(listener, "G1 E10.00 F300", request, sizeof(request)));
    owner_action("cancel", owner, "200 OK");
    filament_dump.owner_until = monotonic_ms() - 1;
    dump_tick(&machine, &console);

    int attempts = 0;
    for (int i = 0; i < 5; i++) {
        filament_dump.retry_barrier_at = 0;
        dump_tick(&machine, &console);
        int barrier = accept(listener, NULL, NULL);
        if (barrier < 0) {
            assert(errno == EAGAIN);
            continue;
        }
        ssize_t n = recv(barrier, request, sizeof(request) - 1, 0);
        assert(n > 0);
        request[n] = 0;
        assert(strstr(request, "\"script\":\"M400\""));
        attempts++;
        native_reply(barrier, "{\"id\":204,\"error\":{}}\003");
        close(barrier);
        dump_tick(&machine, &console);
    }
    assert(attempts == 3);
    assert(!filament_dump.running && !filament_dump.awaiting_completion);
    action("dump_filament:cancel", "\"reason\":\"recovery\"");
    action("extrude:10", "409 Conflict");
    action("dump_filament", "409 Conflict");

    /* Heaters may be turned off even if MQTT is stale. The console only
     * connects to this test listener, and no reboot command is launched. */
    machine.last_message = 0;
    action("system:heaters_off", "202 Accepted");
    struct pollfd signal = {.fd = listener, .events = POLLIN};
    assert(poll(&signal, 1, 2000) == 1);
    int heater = accept(listener, NULL, NULL);
    assert(heater >= 0);
    struct timeval timeout = {2, 0};
    assert(!setsockopt(heater, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)));
    size_t used = 0;
    do {
        ssize_t n = recv(heater, request + used, sizeof(request) - 1 - used, 0);
        assert(n > 0);
        used += (size_t)n;
        request[used] = 0;
    } while (!strstr(request, "\"script\":\"TURN_OFF_HEATERS\""));
    close(heater);
    request_action("/api/recovery/reboot", "REBOOT_AFTER_EMERGENCY", "202 Accepted");
    reboot_launcher = failed_reboot;
    reboot_due = 0;
    recovery_tick();
    assert(!reboot_pending);
    action("extrude:10", "409 Conflict");

    action("dump_filament:retry_completion", "\"awaiting_completion\":true");
    dump_tick(&machine, &console);
    int barrier = native_request(listener, "\"script\":\"M400\"", request, sizeof(request));
    native_reply(barrier, "{\"id\":204,\"result\":{}}\003");
    close(barrier);
    dump_tick(&machine, &console);
    action("dump_filament:cancel", "\"reason\":\"cancelled\"");

    long long deadline = monotonic_ms() + 2000;
    console_snapshot snapshot;
    do {
        assert(monotonic_ms() < deadline);
        struct timespec pause = {.tv_nsec = 1000000};
        nanosleep(&pause, NULL);
        console_take_snapshot(&console, &snapshot);
    } while (snapshot.busy);
    machine.last_message = time(NULL);
    start(999);
    action("dump_filament:cancel", "200 OK");
    finish("cancelled", 0);
}


static void dump_marker_survives_service_restart(int listener) {
    snprintf(dump_marker_path, sizeof(dump_marker_path), "%s/motion", native_dir);
    start(999);
    queue_step(listener, hot_occupied);
    dump_tick(&machine, &console);
    char request[512];
    int move = native_request(listener, "G1 E10.00 F300", request, sizeof(request));
    assert(access(dump_marker_path, F_OK) == 0);
    plates_exchange_close(&filament_dump.exchange);
    close(move);

    memset(&filament_dump, 0, sizeof(filament_dump));
    filament_dump.exchange.fd = -1;
    dump_restore();
    action("extrude:10", "409 Conflict");
    action("dump_filament:cancel", "\"reason\":\"recovery\"");
    action("dump_filament:retry_completion", "\"awaiting_completion\":true");
    dump_tick(&machine, &console);
    int barrier = native_request(listener, "\"script\":\"M400\"", request, sizeof(request));
    native_reply(barrier, "{\"id\":204,\"result\":{}}\003");
    close(barrier);
    dump_tick(&machine, &console);
    finish("cancelled", 0);
    assert(access(dump_marker_path, F_OK) < 0 && errno == ENOENT);
    assert(!dump_blocks_motion());
    dump_marker_path[0] = 0;
}

static void dump_recovery_active_job(int listener) {
    snprintf(dump_marker_path, sizeof(dump_marker_path), "%s/motion", native_dir);
    assert(dump_arm_motion());
    filament_dump.motion_armed = 0;
    dump_restore();
    assert(dump_recovery_required && !atomic_load(&console.emergency_sent));
    action("dump_filament:retry_completion", "\"awaiting_completion\":true");
    dump_tick(&machine, &console);
    char request[512];
    int barrier = native_request(listener, "\"script\":\"M400\"", request, sizeof(request));
    native_reply(barrier, "{\"id\":204,\"error\":{}}\003");
    close(barrier);
    dump_tick(&machine, &console);
    assert(dump_recovery_required && !filament_dump.awaiting_completion);

    const char *path = "/api/recovery/reboot", *confirmation = "REBOOT_AFTER_EMERGENCY";
    machine.machine_status = 2;
    machine.print_enabled = 1;
    machine.job_status_active = machine.job_state_active = 1;
    machine.job_status_at = machine.job_state_at = machine.last_message = time(NULL);
    strcpy(machine.print_state, "printing");
    request_action(path, confirmation, "409 Conflict");
    action("system:heaters_off", "409 Conflict");
    assert(accept(listener, NULL, NULL) == -1 && errno == EAGAIN);

    machine.machine_status = 1;
    machine.job_status_active = 0;
    strcpy(machine.print_state, "paused");
    action("system:heaters_off", "409 Conflict");
    request_action(path, confirmation, "409 Conflict");

    machine.last_message -= 16;
    machine.job_state_at -= 16;
    request_action(path, confirmation, "409 Conflict");
    machine.job_state_active = 0; /* A new explicit idle report clears the cache. */
    request_action(path, confirmation, "202 Accepted");
    reboot_launcher = failed_reboot;
    unsigned before = reboot_calls;
    reboot_due = 0;
    recovery_tick();
    assert(!reboot_pending && reboot_calls == before + 1);

    strcpy(machine.print_state, "standby");
    machine.last_message = time(NULL);
    request_action(path, confirmation, "202 Accepted");
    machine.machine_status = 2;
    machine.job_status_active = machine.job_state_active = 1;
    machine.job_status_at = machine.job_state_at = time(NULL);
    strcpy(machine.print_state, "printing");
    reboot_due = 0;
    recovery_tick();
    assert(!reboot_pending && reboot_calls == before + 1 && !strcmp(reboot_error, "printer_busy"));

    action("dump_filament:retry_completion", "\"awaiting_completion\":true");
    dump_tick(&machine, &console);
    barrier = native_request(listener, "\"script\":\"M400\"", request, sizeof(request));
    native_reply(barrier, "{\"id\":204,\"result\":{}}\003");
    close(barrier);
    dump_tick(&machine, &console);
    assert(!dump_blocks_motion());
    dump_marker_path[0] = 0;
}

static void dump_previous_boot_marker(void) {
    snprintf(dump_marker_path, sizeof(dump_marker_path), "%s/motion", native_dir);
    FILE *marker = fopen(dump_marker_path, "w");
    assert(marker && fputs("00000000-0000-0000-0000-000000000000\n", marker) >= 0 && !fclose(marker));
    dump_restore();
    assert(!dump_blocks_motion() && !filament_dump.motion_armed);
    assert(dump_arm_motion()); /* An old marker must allow arming a new move. */
    filament_dump.motion_armed = 0;
    dump_restore();
    assert(dump_blocks_motion() && filament_dump.motion_armed);
    dump_disarm_motion();
    dump_marker_path[0] = 0;
}

static void send_test_status(int peer, const char *topic, const char *json) {
    size_t topic_len = strlen(topic), json_len = strlen(json);
    size_t remaining = 2 + topic_len + json_len;
    unsigned char header[7] = {0x30};
    size_t used = 1;
    do {
        unsigned char digit = remaining % 128;
        remaining /= 128;
        header[used++] = digit | (remaining ? 128 : 0);
    } while (remaining);
    header[used++] = 0;
    header[used++] = topic_len;
    assert(write(peer, header, used) == (ssize_t)used);
    assert(write(peer, topic, topic_len) == (ssize_t)topic_len);
    assert(write(peer, json, json_len) == (ssize_t)json_len);
}

static void publish_test_status(int peer, const char *topic, const char *json) {
    send_test_status(peer,topic,json);
    assert(!mqtt_process(&machine));
}

static void motion_status_fixture(int pair[2]) {
    mqtt_init(&machine);
    assert(!socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, pair));
    machine.fd = pair[0];
    machine.connected = machine.registered = machine.have_machine_status = 1;
    machine.machine_status = 2;
    machine.last_message = time(NULL);
    machine.motion_snapshot_at = machine.motion_status_at = machine.motion_temperature_at = machine.last_message;
    machine.snapshot_len = 1;
    machine.have_extruder_temp = machine.have_position = 1;
    machine.extruder_temp = 190;
    strcpy(machine.homed_axes, "xyz");
    strcpy(machine.serial, "test");
    strcpy(machine.client_id, "control");
}

static void begin_motion_readback(int native[2]) {
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, native));
    uds_init(&telemetry);
    telemetry.fd = native[0];
    const char frame[] = "{\"id\":11,\"result\":{\"eventtime\":1,\"status\":{"
        "\"toolhead\":{\"homed_axes\":\"xyz\"},\"gcode_move\":{\"homing_origin\":[0,0,0,0]}}}}";
    assert(uds_message(&telemetry, frame, sizeof(frame) - 1));
    uds_motion_light(&telemetry, &machine);
    double offset;
    assert(z_offset_readback(&offset) && offset == 0);
}

static void mqtt_machine_status_envelopes(void) {
    const char *status = "elegoo/test/api_status", *reply = "elegoo/test/control/api_response";
    const char *topics[] = {status, reply, status, reply};
    const char *formats[] = {
        "{\"machine_status\":{\"status\":1,\"sub_status\":%d}}",
        "{\"machine_status\":{\"status\":1,\"sub_status\":%d}}",
        "{\"method\":6000,\"result\":{\"machine_status\":{\"status\":1,\"sub_status\":%d}}}",
        "{\"id\":1002,\"method\":1002,\"result\":{\"error_code\":0,\"machine_status\":{\"status\":1,\"sub_status\":%d}}}",
    };
    for (size_t i = 0; i < sizeof(topics) / sizeof(topics[0]); i++) {
        int pair[2], native[2];
        motion_status_fixture(pair);
        begin_motion_readback(native);
        char frame[256];
        snprintf(frame, sizeof(frame), formats[i], 2503);
        publish_test_status(pair[1], topics[i], frame);
        assert(machine.machine_status == 1);
        action("extrude:5", "409 Conflict");
        action("zoffset:adjust:0.01", "409 Conflict");
        assert(mqtt_stopping(&machine));
        const char native_stop[] = "{\"method\":\"cc2_status\",\"params\":{\"eventtime\":2,\"status\":{"
            "\"print_stats\":{\"state\":\"cancelled\",\"machine_sub_status\":2503}}}}";
        assert(uds_message(&telemetry, native_stop, sizeof(native_stop) - 1));
        uds_motion_light(&telemetry, &machine);
        snprintf(frame, sizeof(frame), formats[i], 2504);
        publish_test_status(pair[1], topics[i], frame);
        assert(mqtt_effective_status(&machine) == 1);
        char script[700], reason[256];
        assert(control_build_script("extrude:5", &machine, script, sizeof(script), reason, sizeof(reason)));
        assert(strstr(script, "G1 E5.00"));
        assert(control_build_script("zoffset:adjust:0.01", &machine, script, sizeof(script), reason, sizeof(reason)));
        assert(strstr(script, "SET_GCODE_OFFSET") && strstr(script, "MOVE=1"));
        close(native[1]);
        uds_close(&telemetry);
        close(pair[1]);
        mqtt_close(&machine);
    }
    int pair[2];
    motion_status_fixture(pair);
    publish_test_status(pair[1], status, "{\"method\":6000,\"machine_status\":{\"status\":1,\"sub_status\":0},"
                        "\"result\":{\"machine_status\":{\"status\":2,\"sub_status\":2503}}}");
    publish_test_status(pair[1], status, "{\"machine_status\":{\"status\":1,\"status\":2,\"sub_status\":0}}");
    publish_test_status(pair[1], status, "{\"method\":1002,\"result\":{\"machine_status\":{\"status\":1,\"sub_status\":0}}}");
    publish_test_status(pair[1], reply, "{\"method\":6000,\"result\":{\"machine_status\":{\"status\":1,\"sub_status\":0}}}");
    publish_test_status(pair[1], reply, "{\"method\":1002,\"result\":{\"error_code\":1,\"machine_status\":{\"status\":1,\"sub_status\":0}}}");
    assert(machine.machine_status == 2 && !machine.have_sub_status);
    close(pair[1]);
    mqtt_close(&machine);
}

static void mqtt_token_budget(void) {
    int pair[2], native[2];
    motion_status_fixture(pair);
    begin_motion_readback(native);
    machine.machine_status = 1;
    char script[700], reason[256];
    assert(control_build_script("extrude:5", &machine, script, sizeof(script), reason, sizeof(reason)));
    assert(control_build_script("zoffset:adjust:0.01", &machine, script, sizeof(script), reason, sizeof(reason)));
    machine.last_message -= 5;
    time_t before = machine.last_message;
    char frame[1500] = "{\"machine_status\":{\"status\":1,\"sub_status\":2503},\"values\":[";
    size_t used = strlen(frame);
    for (int i = 0; i < 640; i++) {
        if (i) frame[used++] = ',';
        frame[used++] = '0';
    }
    strcpy(frame + used, "]}");
    publish_test_status(pair[1], "elegoo/test/api_status", frame);
    action("extrude:5", "409 Conflict");
    assert(machine.machine_status == 1 && machine.last_message == before && !machine.have_sub_status);
    machine.stop_report.status = 2503;
    memcpy(strstr(frame, "2503"), "2504", 4);
    strcpy(frame + used, "],\"canvas_info\":{\"canvas_list\":[]}}");
    publish_test_status(pair[1], "elegoo/test/api_status", frame);
    assert(!machine.canvas_snapshot_len && !machine.canvas_revision);
    action("extrude:5", "409 Conflict");
    action("zoffset:adjust:0.01", "409 Conflict");
    assert(mqtt_stopping(&machine) && machine.last_message == before);
    publish_test_status(pair[1], "elegoo/test/api_status", "{\"extruder\":{\"temperature\":190}}");
    publish_test_status(pair[1], "elegoo/test/control/api_response", "{\"type\":\"PONG\"}");
    action("extrude:5", "409 Conflict");
    action("zoffset:adjust:0.01", "409 Conflict");
    publish_test_status(pair[1], "elegoo/test/api_status",
                        "{\"machine_status\":{\"status\":1,\"sub_status\":0}}");
    assert(!control_build_script("home:ALL", &machine, script, sizeof(script), reason, sizeof(reason)));
    assert(!control_build_script("extrude:5", &machine, script, sizeof(script), reason, sizeof(reason)));
    publish_test_status(pair[1], "elegoo/test/control/api_response",
                        "{\"method\":1002,\"result\":{\"machine_status\":{\"status\":1,\"sub_status\":0}}}");
    assert(control_build_script("home:ALL", &machine, script, sizeof(script), reason, sizeof(reason)));
    assert(control_build_script("extrude:5", &machine, script, sizeof(script), reason, sizeof(reason)));
    close(native[1]);
    uds_close(&telemetry);
    close(pair[1]);
    mqtt_close(&machine);
}

static void mqtt_foreign_reconnect(void) {
    const char *own = "elegoo/test/control/api_response";
    const char idle[] = "{\"method\":1002,\"result\":{\"machine_status\":{\"status\":1,\"sub_status\":0},"
        "\"print_status\":{\"state\":\"standby\"},\"extruder\":{\"temperature\":190}}}";
    int pair[2], native[2];
    motion_status_fixture(pair);
    publish_test_status(pair[1], own, idle);
    begin_motion_readback(native);
    char script[700], reason[256];
    assert(control_build_script("extrude:5", &machine, script, sizeof(script), reason, sizeof(reason)));
    close(pair[1]);
    mqtt_close(&machine);
    assert(!socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, pair));
    machine.fd = pair[0];
    machine.connected = 1;
    publish_test_status(pair[1], "elegoo/test/another-client/api_response",
        "{\"method\":1002,\"id\":1002,\"result\":{\"error_code\":0,\"machine_status\":{\"status\":2},"
        "\"print_status\":{\"state\":\"printing\"},\"extruder\":{\"temperature\":205}}}");
    publish_test_status(pair[1], "elegoo/test/control/register_response",
        "{\"client_id\":\"control\",\"error\":\"ok\"}");
    assert(machine.registered && !machine.snapshot_len);
    mqtt_tick(&machine);
    char request[2048];
    int n = recv(pair[1], request, sizeof(request), MSG_DONTWAIT);
    assert(n > 0 && memmem(request, (size_t)n, "\"method\":1002", strlen("\"method\":1002")));
    action("extrude:5", "409 Conflict");
    publish_test_status(pair[1], own, idle);
    const char printing[] = "{\"method\":\"cc2_status\",\"params\":{\"eventtime\":2,\"status\":{"
        "\"print_stats\":{\"state\":\"printing\"}}}}";
    assert(uds_message(&telemetry, printing, sizeof(printing) - 1));
    action("extrude:5", "409 Conflict");
    action("move:X:1", "409 Conflict");
    action("home:ALL", "409 Conflict");
    close(native[1]);
    uds_close(&telemetry);
    close(pair[1]);
    mqtt_close(&machine);
}

static const char motion_idle_snapshot[] =
    "{\"method\":1002,\"result\":{\"machine_status\":{\"status\":1,\"sub_status\":0},"
    "\"print_status\":{\"state\":\"standby\"},\"extruder\":{\"temperature\":190,\"target\":200},"
    "\"gcode_move\":{\"x\":10,\"y\":10,\"z\":5}}}";

static void expect_snapshot_request(int peer) {
    char request[2048];
    struct pollfd p={peer,POLLIN,0};
    assert(poll(&p,1,2500)==1);
    ssize_t n=recv(peer,request,sizeof(request),MSG_DONTWAIT);
    const char method[]="\"method\":1002";
    const char topic[]="elegoo/test/control/api_request";
    assert(n>0&&memmem(request,(size_t)n,topic,sizeof(topic)-1)&&
           memmem(request,(size_t)n,method,sizeof(method)-1));
}

static void *reply_to_motion_refresh(void *context) {
    int peer=*(int *)context;
    expect_snapshot_request(peer);
    send_test_status(peer,"elegoo/test/control/api_response",motion_idle_snapshot);
    return NULL;
}

static void wait_for_test_console(void) {
    console_snapshot result;
    for(int attempt=0;attempt<100;attempt++){
        console_take_snapshot(&console,&result);
        if(!result.busy)return;
        usleep(10000);
    }
    assert(!"test console still running");
}

static void mqtt_motion_first_press(void) {
    const char *own="elegoo/test/control/api_response";
    int pair[2],native[2];
    motion_status_fixture(pair);
    begin_motion_readback(native);
    publish_test_status(pair[1],own,motion_idle_snapshot);
    machine.motion_snapshot_at-=11;
    machine.last_snapshot_request=machine.motion_snapshot_at;
    assert(mqtt_motion_fresh(&machine));
    long long earliest=monotonic_ms()+1000;
    request_control_http("GET","/api/printer","X-CC2-Motion: 1\r\n","","200 OK");
    expect_snapshot_request(pair[1]);
    long long latest=monotonic_ms()+1000;
    /* Rejected telemetry invalidates motion, but the poll reply can still arrive.
     * Press later so a new one-second deadline would exceed the poll's window. */
    publish_test_status(pair[1],"elegoo/test/api_status","{\"machine_status\":");
    assert(!mqtt_motion_fresh(&machine));
    usleep(10000);
    long long deadline=request_control_http("POST","/api/control","","home:ALL","motion_refreshing");
    assert(deadline>=earliest && deadline<=latest);
    publish_test_status(pair[1],own,motion_idle_snapshot);
    send_test_status(pair[1],"elegoo/test/api_status",
        "{\"method\":6000,\"result\":{\"extruder\":{\"temperature\":190}}}");
    action("home:ALL","202 Accepted");
    wait_for_test_console();

    const char *actions[]={"home:ALL","extrude:5","move:X:1","zoffset:adjust:0.01"};
    for(size_t i=0;i<sizeof(actions)/sizeof(actions[0]);i++){
        machine.motion_status_at=machine.motion_snapshot_at=time(NULL)-16;
        machine.last_snapshot_request=machine.motion_snapshot_at;
        pthread_t responder;
        assert(!pthread_create(&responder,NULL,reply_to_motion_refresh,&pair[1]));
        action(actions[i],"202 Accepted");
        assert(!pthread_join(responder,NULL));
        wait_for_test_console();
    }
    z_offset_pending=z_offset_session=0;
    close(native[1]);
    uds_close(&telemetry);
    close(pair[1]);
    mqtt_close(&machine);
}

static void emergency_during_motion_refresh(int listener) {
    int source[2], motion[2], emergency[2];
    motion_status_fixture(source);
    machine.motion_snapshot_at=0;
    control_http_pair(motion);
    control_http_pair(emergency);
    char move[]="POST /api/control HTTP/1.1\r\nHost: localhost\r\nX-CC2-Request: 1\r\n\r\nhome:x";
    char stop[]="POST /api/control HTTP/1.1\r\nHost: localhost\r\nX-CC2-Request: 1\r\n\r\nsystem:emergency_stop";
    long long deadline=0;
    assert(dispatch_client(motion[0],move,strlen(move),".",&machine,&console,&deadline)==HTTP_DEFER_MOTION);
    assert(deadline>monotonic_ms()&&!motion_wait_finished(deadline,&machine,&console));
    expect_snapshot_request(source[1]);
    char previous_socket[sizeof(console.socket_path)];
    memcpy(previous_socket,console.socket_path,sizeof(previous_socket));
    snprintf(console.socket_path,sizeof(console.socket_path),"%s",native_socket);
    pid_t firmware=fork();
    assert(firmware>=0);
    if(!firmware){
        struct pollfd ready={listener,POLLIN,0};
        if(poll(&ready,1,2000)!=1)_exit(2);
        int fd=accept(listener,NULL,NULL);
        char frame[128];
        static const char expected[]="{\"id\":112,\"method\":\"emergency_stop\",\"params\":{}}\003";
        if(fd<0||recv(fd,frame,sizeof(expected)-1,MSG_WAITALL)!=sizeof(expected)-1||
           memcmp(frame,expected,sizeof(expected)-1))_exit(2);
        static const char reply[]="{\"id\":112,\"result\":{}}\003";
        if(write(fd,reply,sizeof(reply)-1)!=sizeof(reply)-1)_exit(3);
        close(fd);
        _exit(0);
    }
    assert(!handle_client(emergency[0],stop,strlen(stop),".",&machine,&console));
    assert(atomic_load(&console.emergency_sent)&&motion_wait_finished(deadline,&machine,&console));
    assert(!dispatch_client(motion[0],move,strlen(move),".",&machine,&console,&deadline));
    char response[512];
    ssize_t got=recv(emergency[1],response,sizeof(response)-1,MSG_DONTWAIT);
    assert(got>0);response[got]=0;assert(strstr(response,"202 Accepted"));
    got=recv(motion[1],response,sizeof(response)-1,MSG_DONTWAIT);
    assert(got>0);response[got]=0;assert(strstr(response,"409 Conflict"));
    int status;
    assert(waitpid(firmware,&status,0)==firmware&&WIFEXITED(status)&&!WEXITSTATUS(status));
    memcpy(console.socket_path,previous_socket,sizeof(previous_socket));
    close(motion[0]);close(motion[1]);close(emergency[0]);close(emergency[1]);
    close(source[1]);mqtt_close(&machine);
    atomic_store(&console.emergency_sent,0);
}

static void mqtt_motion_snapshot_refresh(void) {
    const char *own="elegoo/test/control/api_response", *status="elegoo/test/api_status";
    const char *foreign="elegoo/test/other/api_response", *pong="{\"type\":\"PONG\"}";
    const char *actions[]={"extrude:5","home:ALL","move:X:1","zoffset:adjust:0.01"};
    int pair[2], native[2];
    motion_status_fixture(pair);
    begin_motion_readback(native);
    publish_test_status(pair[1],own,motion_idle_snapshot);
    machine.motion_snapshot_at-=16;
    assert(mqtt_recent(machine.motion_status_at,time(NULL)));
    assert(!mqtt_motion_fresh(&machine));
    publish_test_status(pair[1],status,"{\"method\":6000,\"result\":{\"extruder\":{\"temperature\":190.5}}}");
    publish_test_status(pair[1],foreign,pong);
    action("extrude:5","Refreshing printer state. Try again.");
    char request[2048];
    int n=recv(pair[1],request,sizeof(request),MSG_DONTWAIT);
    assert(n>0&&memmem(request,(size_t)n,"\"method\":1002",strlen("\"method\":1002")));
    /* A lost refresh has spent its wait. No new request means no new deadline. */
    assert(!request_control_http("POST","/api/control","","home:ALL","motion_refreshing"));
    assert(recv(pair[1],request,sizeof(request),MSG_DONTWAIT)<0&&errno==EAGAIN);

    publish_test_status(pair[1],own,motion_idle_snapshot);
    publish_test_status(pair[1],foreign,pong);
    publish_test_status(pair[1],foreign,
        "{\"method\":1002,\"result\":{\"machine_status\":{\"status\":2}}}");
    char oversized_foreign[20001];
    memset(oversized_foreign,' ',sizeof(oversized_foreign)-1);
    oversized_foreign[sizeof(oversized_foreign)-1]=0;
    send_test_status(pair[1],foreign,oversized_foreign);
    assert(!mqtt_process(&machine) && machine.discard_remaining);
    assert(!mqtt_motion_fresh(&machine));
    while(machine.discard_remaining)assert(!mqtt_process(&machine));
    char script[700], reason[256];
    for(size_t i=0;i<sizeof(actions)/sizeof(actions[0]);i++)
        assert(control_build_script(actions[i],&machine,script,sizeof(script),reason,sizeof(reason)));

    publish_test_status(pair[1],own,
        "{\"method\":1002,\"result\":{\"machine_status\":{\"status\":2},\"print_status\":{\"state\":\"printing\"}}}");
    publish_test_status(pair[1],status,"{\"method\":6000,\"result\":{\"machine_status\":{\"progress\":46}}}");
    publish_test_status(pair[1],foreign,pong);
    assert(control_build_script("zoffset:adjust:0.01",&machine,script,sizeof(script),reason,sizeof(reason)));
    close(native[1]);
    uds_close(&telemetry);
    close(pair[1]);
    mqtt_close(&machine);
}

static void homing_restores_preheat_target(void) {
    const char *own="elegoo/test/control/api_response", *status="elegoo/test/api_status";
    int pair[2];
    motion_status_fixture(pair);
    publish_test_status(pair[1],own,
        "{\"method\":1002,\"result\":{\"machine_status\":{\"status\":1,\"sub_status\":0},"
        "\"extruder\":{\"temperature\":25,\"target\":0}}}");
    char script[700], reason[256];
    assert(control_build_script("preheat:200:0",&machine,script,sizeof(script),reason,sizeof(reason)));
    publish_test_status(pair[1],status,"{\"method\":6000,\"result\":{\"extruder\":{\"target\":200}}}");
    machine.motion_target_at-=16;
    publish_test_status(pair[1],status,"{\"method\":6000,\"result\":{\"extruder\":{\"temperature\":198}}}");
    publish_test_status(pair[1],own,
        "{\"method\":1002,\"result\":{\"machine_status\":{\"status\":1,\"sub_status\":0}}}");
    assert(control_build_script("home:ALL",&machine,script,sizeof(script),reason,sizeof(reason)));
    assert(strstr(script,"SET_HEATER_TEMPERATURE HEATER=extruder TARGET=200.0"));
    close(pair[1]);
    mqtt_close(&machine);
}

static void dump_recovery_job_snapshot_gap(int rejected) {
    const char *own="elegoo/test/control/api_response", *status="elegoo/test/api_status";
    const char *job=rejected
        ? "{\"method\":1002,\"result\":{\"machine_status\":{\"status\":2}}}"
        : "{\"method\":1002,\"result\":{\"machine_status\":{\"status\":1},\"print_status\":{\"state\":\"paused\"}}}";
    const char *reboot="/api/recovery/reboot", *confirm="REBOOT_AFTER_EMERGENCY";
    int pair[2];
    motion_status_fixture(pair);
    publish_test_status(pair[1],own,job);
    dump_recovery_required=1;
    machine.job_telemetry_at-=16;
    machine.job_status_at-=16;
    machine.job_state_at-=16;
    if(rejected){
        publish_test_status(pair[1],status,"{\"machine_status\":");
        publish_test_status(pair[1],status,"{\"method\":6000,\"result\":{\"machine_status\":{\"progress\":46}}}");
    }else{
        publish_test_status(pair[1],own,"{\"type\":\"PONG\"}");
    }

    action("system:heaters_off","409 Conflict");
    expect_snapshot_request(pair[1]);
    request_action(reboot,confirm,"409 Conflict");
    char duplicate[32];
    assert(recv(pair[1],duplicate,sizeof(duplicate),MSG_DONTWAIT)<0&&errno==EAGAIN);
    publish_test_status(pair[1],own,"{\"method\":1002,\"result\":{\"machine_status\":{\"status\":1}}}");
    assert(!dump_recovery_job_active(&machine,&console));
    machine.job_telemetry_at-=16;
    assert(!dump_recovery_job_active(&machine,&console));
    dump_recovery_required=0;
    close(pair[1]);
    mqtt_close(&machine);
}

static void dump_recovery_sync_during_print(void) {
    int pair[2];
    motion_status_fixture(pair);
    const char *own="elegoo/test/control/api_response", *motion="X-CC2-Motion: 1\r\n";
    publish_test_status(pair[1],own,motion_idle_snapshot);
    dump_recovery_required=1;
    assert(!dump_recovery_job_active(&machine,&console));
    /* A print starts just before Sync. The next poll is already due. */
    machine.automatic_snapshot_attempts=9;
    machine.motion_snapshot_at-=10;
    machine.last_snapshot_request=machine.motion_snapshot_at;
    request_action("/api/canvas/refresh","","202 Accepted");
    request_control_http("GET","/api/printer",motion,"","200 OK");
    assert(machine.snapshot_request_attempts==1);
    expect_snapshot_request(pair[1]);
    /* Rearming discovery would let a tick take the next poll after reconnect. */
    assert(machine.automatic_snapshot_attempts==9);
    /* A second Sync must not bypass the throttle while the reply is pending. */
    request_action("/api/canvas/refresh","","202 Accepted");
    request_control_http("GET","/api/printer",motion,"","200 OK");
    assert(machine.snapshot_request_attempts==1);
    publish_test_status(pair[1],own,
        "{\"method\":1002,\"result\":{\"machine_status\":{\"status\":2},\"print_status\":{\"state\":\"printing\"}}}");
    action("system:heaters_off","Printer is printing or paused");
    dump_recovery_required=0;
    close(pair[1]);
    mqtt_close(&machine);
}

static void dump_recovery_disconnected(void) {
    int pair[2];
    motion_status_fixture(pair);
    const char *own="elegoo/test/control/api_response";
    publish_test_status(pair[1],own,"{\"method\":1002,\"result\":{\"machine_status\":{\"status\":2}}}");
    dump_recovery_required=1;
    action("system:heaters_off","Printer is printing or paused");
    close(pair[1]);
    mqtt_close(&machine);
    machine.job_status_at-=16;
    action("system:heaters_off","Job state unknown");
    request_action("/api/recovery/reboot","REBOOT_AFTER_EMERGENCY","Job state unknown");
    assert(!reboot_pending);
    const char *sync="/api/canvas/refresh";
    request_action(sync,"","503 Service Unavailable");
    assert(!socketpair(AF_UNIX,SOCK_STREAM|SOCK_NONBLOCK,0,pair));
    machine.fd=pair[0];
    machine.connected=1;
    machine.automatic_registration_attempts=machine.automatic_snapshot_attempts=9;
    request_action(sync,"","503 Service Unavailable");
    assert(machine.automatic_registration_attempts==9&&machine.automatic_snapshot_attempts==9);
    action("system:heaters_off","Job state unknown");
    request_action("/api/canvas/auto-refill","on","Filament dump motion completion is unconfirmed");
    publish_test_status(pair[1],"elegoo/test/control/register_response",
                        "{\"client_id\":\"control\",\"error\":\"ok\"}");
    assert(machine.registered);
    machine.discovery_ready_at=0;
    request_action(sync,"","202 Accepted");
    char request[512];
    ssize_t n=recv(pair[1],request,sizeof(request),MSG_DONTWAIT);
    assert(n>0 && memmem(request,(size_t)n,"\"method\":2005",strlen("\"method\":2005")));
    mqtt_tick(&machine);
    assert(!machine.snapshot_request_attempts&&machine.automatic_snapshot_attempts==9);
    /* Sync alone cannot release the veto. The refused action requests the snapshot. */
    action("system:heaters_off","Job state unknown");
    request_action("/api/recovery/reboot","REBOOT_AFTER_EMERGENCY","Job state unknown");
    expect_snapshot_request(pair[1]);
    publish_test_status(pair[1],own,motion_idle_snapshot);
    assert(!dump_recovery_job_active(&machine,&console));
    dump_recovery_required=0;
    close(pair[1]);
    mqtt_close(&machine);
}

static void dump_recovery_job_delta(void) {
    int pair[2];
    motion_status_fixture(pair);
    publish_test_status(pair[1],"elegoo/test/control/api_response",
        "{\"method\":1002,\"result\":{\"machine_status\":{\"status\":2},\"print_status\":{\"state\":\"printing\"}}}");
    dump_recovery_required=1;
    machine.job_status_at-=16;
    machine.job_state_at-=16;
    machine.job_telemetry_at-=16;
    assert(!mqtt_job_session_live(&machine,time(NULL)));
    publish_test_status(pair[1],"elegoo/test/api_status",
        "{\"method\":6000,\"result\":{\"machine_status\":{\"progress\":46}}}");
    assert(mqtt_job_session_live(&machine,time(NULL)));
    assert(dump_recovery_job_active(&machine,&console));
    action("system:heaters_off","409 Conflict");
    request_action("/api/recovery/reboot","REBOOT_AFTER_EMERGENCY","409 Conflict");
    machine.job_telemetry_at-=16;
    assert(!mqtt_job_session_live(&machine,time(NULL)));
    assert(dump_recovery_job_active(&machine,&console));
    expect_snapshot_request(pair[1]);
    publish_test_status(pair[1],"elegoo/test/api_status","{\"machine_status\":");
    assert(!machine.job_telemetry_at);
    publish_test_status(pair[1],"elegoo/test/control/api_response",
        "{\"method\":1002,\"result\":{\"machine_status\":{\"status\":1}}}");
    assert(!dump_recovery_job_active(&machine,&console));
    dump_recovery_required=0;
    close(pair[1]);
    mqtt_close(&machine);
}

static void mqtt_legacy_filename(void) {
    const char *topic = "elegoo/test/api_status";
    const char *frames[] = {
        "{\"method\":6000,\"result\":{\"machine_status\":{\"status\":2,\"sub_status\":0},"
        "\"print_status\":{\"state\":\"printing\",\"filename\":\"caf\xe9.gcode\"}}}",
        "{\"method\":6000,\"result\":{\"machine_status\":{\"status\":2,\"sub_status\":0},"
        "\"print_status\":{\"state\":\"printing\",\"filename\":\"foo\tbar.gcode\"}}}",
        "{\"machine_status\":{\"status\":2,\"sub_status\":0},"
        "\"print_status\":{\"state\":\"printing\",\"filename\":\"caf\xe9.gcode\"}}",
        "{\"method\":1002,\"result\":{\"machine_status\":{\"status\":2,\"sub_status\":0},"
        "\"print_status\":{\"state\":\"printing\",\"filename\":\"caf\xe9.gcode\"}}}",
    };
    for (size_t i=0;i<sizeof(frames)/sizeof(*frames);i++) {
        int pair[2], native[2];
        motion_status_fixture(pair);
        begin_motion_readback(native);
        machine.machine_status = 1;
        char script[700], reason[256];
        assert(control_build_script("extrude:5", &machine, script, sizeof(script), reason, sizeof(reason)));
        publish_test_status(pair[1],i==3?"elegoo/test/control/api_response":topic,frames[i]);
        action("extrude:5", "409 Conflict");
        action("move:X:1", "409 Conflict");
        action("home:ALL", "409 Conflict");
        assert(machine.machine_status == 2 && !strcmp(machine.print_state, "printing"));
        assert(!strcmp(machine.filename, i==1?"foo\tbar.gcode":"caf\xc3\xa9.gcode"));
        if(i==3){
            ng_json json;
            assert(ng_json_parse(&json,machine.snapshot,machine.snapshot_len));
        }
        close(native[1]);
        uds_close(&telemetry);
        close(pair[1]);
        mqtt_close(&machine);
    }
}

static void dump_recovery_startup_job(void) {
    char marker_dir[]="/tmp/cc2-recovery-startup.XXXXXX";
    assert(mkdtemp(marker_dir));
    snprintf(dump_marker_path,sizeof(dump_marker_path),"%s/motion",marker_dir);
    assert(dump_arm_motion());
    filament_dump.motion_armed=0;
    dump_restore();
    assert(dump_recovery_required&&!atomic_load(&console.emergency_sent));
    const char *path = "/api/recovery/reboot", *confirmation = "REBOOT_AFTER_EMERGENCY";
    const char native_print[] = "{\"method\":\"cc2_status\",\"params\":{\"eventtime\":2,"
        "\"status\":{\"print_stats\":{\"state\":\"printing\"}}}}\003";
    unsigned calls = reboot_calls;
    reboot_launcher = failed_reboot;
    for (int direct=0;direct<2;direct++) {
        int pair[2], native[2];
        motion_status_fixture(pair);
        machine.machine_status = 1;
        machine.registered = 0;
        request_action(path, confirmation, "202 Accepted");
        if (direct) {
            assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, native));
            uds_init(&telemetry);
            telemetry.fd = native[0];
            native_reply(native[1],native_print);
            assert(uds_process(&telemetry)==1);
            assert(!telemetry.ready);
        } else {
            publish_test_status(pair[1], "elegoo/test/api_status",
                "{\"method\":6000,\"result\":{\"machine_status\":{\"status\":2},\"print_status\":{\"state\":\"printing\"}}}");
            assert(!machine.registered);
        }
        reboot_due = recovery_clock();
        recovery_tick();
        assert(reboot_calls == calls && !reboot_pending && !strcmp(reboot_error, "printer_busy"));
        action("system:heaters_off", "409 Conflict");
        request_action(path, confirmation, "409 Conflict");
        if (direct) {
            close(native[1]);
            uds_close(&telemetry);
        }
        close(pair[1]);
        mqtt_close(&machine);
    }
    dump_disarm_motion();
    dump_marker_path[0]=0;
    assert(!rmdir(marker_dir));
}

static void dump_recovery_telemetry_backlog(void) {
    const char *path = "/api/recovery/reboot", *confirmation = "REBOOT_AFTER_EMERGENCY";
    int pair[2], native[2];
    motion_status_fixture(pair);
    begin_motion_readback(native);
    dump_recovery_required = 1;
    machine.machine_status = 1;
    reboot_launcher = failed_reboot;
    unsigned calls = reboot_calls;
    request_action(path, confirmation, "202 Accepted");

    char frame[8000];
    for (int i=0;i<3;i++) {
        int len=snprintf(frame,sizeof(frame),"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":%d,\"status\":{%*s}}}\003",
                         i+2,7800,"");
        assert(len>0&&len<(int)sizeof(frame));
        assert(write(native[1],frame,(size_t)len)==len);
    }
    const char print[] = "{\"method\":\"cc2_status\",\"params\":{\"eventtime\":5,"
        "\"status\":{\"print_stats\":{\"state\":\"printing\"}}}}\003";
    assert(write(native[1],print,sizeof(print)-1)==sizeof(print)-1);
    assert(!uds_process(&telemetry));
    reboot_due = recovery_clock();
    recovery_tick();
    assert(reboot_calls == calls && reboot_pending);
    action("system:heaters_off", "409 Conflict");
    assert(uds_process(&telemetry)==1);
    recovery_tick();
    assert(reboot_calls == calls && !reboot_pending && !strcmp(reboot_error,"printer_busy"));

    close(native[1]);
    uds_close(&telemetry);
    begin_motion_readback(native);
    request_action(path, confirmation, "202 Accepted");
    assert(write(native[1],"{",1)==1 && !uds_process(&telemetry));
    reboot_due = recovery_clock()-10;
    recovery_tick();
    assert(reboot_calls == calls && !reboot_pending && !strcmp(reboot_error,"printer_busy"));
    action("system:heaters_off", "409 Conflict");
    close(native[1]);
    uds_close(&telemetry);
    close(pair[1]);
    mqtt_close(&machine);
    dump_recovery_required = 0;
}

static void stop_latch_new_job(void) {
    int pair[2], native[2];
    const char *topic="elegoo/test/api_status";
    motion_status_fixture(pair);
    begin_motion_readback(native);
    publish_test_status(pair[1],topic,"{\"machine_status\":{\"status\":1,\"sub_status\":2503}}");
    assert(mqtt_stopping(&machine));
    publish_test_status(pair[1],topic,"{\"machine_status\":{\"status\":2,\"sub_status\":1220}}");
    char script[700], reason[256];
    assert(control_build_script("print:pause",&machine,script,sizeof(script),reason,sizeof(reason)));
    assert(!strcmp(script,"PAUSE"));
    assert(control_build_script("print:cancel",&machine,script,sizeof(script),reason,sizeof(reason)));
    assert(!strcmp(script,"CANCEL_PRINT")&&!mqtt_stopping(&machine));

    publish_test_status(pair[1],topic,"{\"machine_status\":{\"status\":1,\"sub_status\":2503}}");
    const char printing[]="{\"method\":\"cc2_status\",\"params\":{\"eventtime\":2,\"status\":{"
        "\"print_stats\":{\"state\":\"printing\",\"machine_sub_status\":1220}}}}";
    assert(uds_message(&telemetry,printing,sizeof(printing)-1));
    uds_motion_light(&telemetry,&machine);
    assert(!mqtt_stopping(&machine));
    action("extrude:5","409 Conflict");
    close(native[1]);
    uds_close(&telemetry);
    close(pair[1]);
    mqtt_close(&machine);
}

int main(int argc, char **argv) {
    uds_init(&telemetry);
    machine.connected = machine.registered = machine.have_machine_status = 1;
    assert(!pthread_mutex_init(&console.lock, NULL));
    if (argc > 1 && !strcmp(argv[1], "mqtt-machine-status-envelopes")) {
        mqtt_machine_status_envelopes();
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "mqtt-foreign-reconnect")) {
        mqtt_foreign_reconnect();
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "dump-recovery-sync-during-print")) {
        dump_recovery_sync_during_print();
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "dump-recovery-disconnected")) {
        dump_recovery_disconnected();
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "mqtt-motion-first-press")) {
        mqtt_motion_first_press();
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "mqtt-motion-snapshot-refresh")) {
        mqtt_motion_snapshot_refresh();
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "homing-restores-preheat-target")) {
        homing_restores_preheat_target();
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "dump-recovery-job-rejected-frame")) {
        dump_recovery_job_snapshot_gap(1);
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "dump-recovery-job-quiet-gap")) {
        dump_recovery_job_snapshot_gap(0);
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "dump-recovery-job-delta")) {
        dump_recovery_job_delta();
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "mqtt-legacy-filename")) {
        mqtt_legacy_filename();
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "dump-recovery-startup-job")) {
        dump_recovery_startup_job();
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "dump-recovery-telemetry-backlog")) {
        dump_recovery_telemetry_backlog();
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "stop-latch-new-job")) {
        stop_latch_new_job();
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "mqtt-token-budget")) {
        mqtt_token_budget();
        return 0;
    }
    if (argc > 1) {
        int listener = native_listener();
        if (!strcmp(argv[1], "dump-recovery-active-job")) dump_recovery_active_job(listener);
        else if (!strcmp(argv[1], "dump-previous-boot-marker")) dump_previous_boot_marker();
        else if (!strcmp(argv[1], "newer-native-pause")) newer_native_pause(listener);
        else if (!strcmp(argv[1], "native-backlog-pause")) native_backlog_pause(listener);
        else if (!strcmp(argv[1], "reject-nonunit-overrides")) reject_nonunit_overrides(listener);
        else if (!strcmp(argv[1], "owner-heartbeat-expiry")) owner_heartbeat_expiry(listener);
        else if (!strcmp(argv[1], "reject-unsettled-sub-status")) reject_unsettled_sub_status(listener);
        else if (!strcmp(argv[1], "delayed-move-cancel")) delayed_move_cancel(listener);
        else if (!strcmp(argv[1], "persistent-barrier-failure")) persistent_barrier_failure(listener);
        else assert(0);
        close(listener);
        unlink(native_socket);
        rmdir(native_dir);
        pthread_mutex_destroy(&console.lock);
        return 0;
    }
    plates_uds = exchange;

    start(2);
    action("dump_filament", "409 Conflict");
    action("extrude:10", "409 Conflict");
    finish("clear", 23);
    assert(moves == 3);
    start(0);
    finish("clear", 0);
    assert(moves == 0);
    start(999);
    finish("limit", 300);
    assert(moves == 30);
    start(30);
    finish("clear", 300);
    assert(moves == 30);
    start(999);
    cold_after = 1;
    finish("cold", 10);
    assert(moves == 1);
    start(999);
    dump_tick(&machine, &console);
    dump_tick(&machine, &console);
    machine.machine_status = 2;
    finish("not_idle", 10);
    start(999);
    native_stopping = 1;
    finish("not_idle", 0);
    start(999);
    omit_sensor = 1;
    finish("sensor", 0);
    start(999);
    reject = 1;
    finish("rejected", 0);
    start(999);
    dump_tick(&machine, &console);
    dump_tick(&machine, &console);
    dump_tick(&machine, &console);
    action("dump_filament:cancel", "200 OK");
    finish("cancelled", 10);
    assert(moves == 1);

    int listener = native_listener();
    newer_native_pause(listener);
    native_backlog_pause(listener);
    incomplete_native_frame_deadline(listener);
    reject_nonunit_overrides(listener);
    owner_heartbeat_expiry(listener);
    reject_unsettled_sub_status(listener);
    delayed_move_cancel(listener);
    persistent_barrier_failure(listener);
    dump_marker_survives_service_restart(listener);
    dump_recovery_active_job(listener);
    dump_previous_boot_marker();
    emergency_during_motion_refresh(listener);
    close(listener);
    unlink(native_socket);
    rmdir(native_dir);
    mqtt_machine_status_envelopes();
    mqtt_token_budget();
    dump_recovery_sync_during_print();
    dump_recovery_disconnected();
    mqtt_motion_first_press();
    mqtt_motion_snapshot_refresh();
    homing_restores_preheat_target();
    dump_recovery_job_delta();
    dump_recovery_job_snapshot_gap(1);
    dump_recovery_job_snapshot_gap(0);
    mqtt_foreign_reconnect();
    mqtt_legacy_filename();
    dump_recovery_startup_job();
    dump_recovery_telemetry_backlog();
    stop_latch_new_job();
    pthread_mutex_destroy(&console.lock);
    puts("PASS: filament dump readback, cap, gates, rejection and cancel");
}
