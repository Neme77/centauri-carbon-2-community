#define main cc2_original_main
#include "../src/main.c"
#undef main
#include <assert.h>

static mqtt_client machine;
static console_state console;
static int moves, clear_after, cold_after, reject, omit_sensor, native_stopping;

static int exchange(const char *query, char **reply, size_t *length) {
    char response[384];
    if (strstr(query, "gcode/script")) {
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
                 "\"filament_switch_sensor filament_sensor\":{%s}}}}",
                 native_stopping ? 2503 : 0, moves >= cold_after ? 169 : 170,
                 omit_sensor ? "" : moves < clear_after ? "\"filament_detected\":true" : "\"filament_detected\":false");
    }
    *reply = strdup(response);
    assert(*reply);
    *length = strlen(response);
    return 0;
}

static void action(const char *command, const char *expected) {
    char request[512], response[512];
    int pair[2];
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
    int len = snprintf(request, sizeof(request),
                       "POST /api/control HTTP/1.1\r\nHost: localhost:%d\r\nX-CC2-Request: 1\r\n\r\n%s", service_http_port, command);
    handle_client(pair[0], request, (size_t)len, ".", &machine, &console);
    close(pair[0]);
    int got = read(pair[1], response, sizeof(response) - 1);
    assert(got > 0);
    response[got] = 0;
    if (!strstr(response, expected)) fprintf(stderr, "%s: %s", command, response);
    assert(strstr(response, expected));
    close(pair[1]);
}

static void start(int sensor_clear_after) {
    moves = reject = omit_sensor = native_stopping = 0;
    clear_after = sensor_clear_after;
    cold_after = 999;
    machine.machine_status = 1;
    machine.last_message = time(NULL);
    action("dump_filament", "200 OK");
}

static void finish(const char *reason, int pushed) {
    for (int i = 0; i < 100 && filament_dump.running; i++) dump_tick(&machine, &console);
    assert(!filament_dump.running);
    assert(strcmp(filament_dump.reason, reason) == 0);
    assert(filament_dump.pushed == pushed);
}

int main(void) {
    machine.connected = machine.registered = machine.have_machine_status = 1;
    assert(!pthread_mutex_init(&console.lock, NULL));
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

    pthread_mutex_destroy(&console.lock);
    puts("PASS: filament dump readback, cap, gates, rejection and cancel");
}
