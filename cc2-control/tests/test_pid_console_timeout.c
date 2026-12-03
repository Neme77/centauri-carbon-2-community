#include <assert.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

/* The real console worker reads synthetic replies with an accelerated clock.
 * No socket, heater, firmware, configuration or real waiting is involved. */
static time_t simulated_seconds;
static int completion_after, disconnect_after, finished_reply, reads, sends;
static char sent_script[1200];

static int fake_socket(int domain, int type, int protocol) {
    (void)domain; (void)type; (void)protocol;
    return 42;
}
static int fake_connect(int fd, const struct sockaddr *address, socklen_t size) {
    (void)fd; (void)address; (void)size;
    return 0;
}
static ssize_t fake_send(int fd, const void *data, size_t size, int flags) {
    (void)fd; (void)flags;
    sends++;
    if (strstr((const char *)data, "gcode/script")) {
        assert(size < sizeof(sent_script));
        memcpy(sent_script, data, size); sent_script[size] = 0;
    }
    return (ssize_t)size;
}
static int fake_poll(struct pollfd *fds, nfds_t count, int timeout) {
    (void)fds; (void)count;
    if (finished_reply) { assert(timeout == 750); return 0; }
    simulated_seconds++;
    return 1;
}
static ssize_t fake_read(int fd, void *data, size_t capacity) {
    (void)fd;
    reads++;
    if (disconnect_after && simulated_seconds >= disconnect_after) return 0;
    static const char temperature[] =
        "{\"id\":0,\"report\":{\"error_code\":0,\"error_level\":0,\"message\":\"B:56.2 /55 T0:140 /140\"}}\003";
    static const char completed[] =
        "{\"report\":{\"message\":\"PID parameters: pid_Kp=22.1 pid_Ki=1.2 pid_Kd=103.4\"}}\003"
        "{\"feedback\":{\"command\":\"pid_calibrate\",\"result\":\"completed\"}}\003"
        "{\"id\":101,\"result\":{}}\003";
    const char *reply = simulated_seconds >= completion_after ? completed : temperature;
    size_t size = strlen(reply);
    assert(size <= capacity);
    memcpy(data, reply, size);
    if (reply == completed) finished_reply = 1;
    return (ssize_t)size;
}
static int fake_close(int fd) { (void)fd; return 0; }
static time_t fake_time(time_t *out) {
    time_t now = 1000 + simulated_seconds;
    if (out) *out = now;
    return now;
}

#define socket fake_socket
#define connect fake_connect
#define send fake_send
#define poll fake_poll
#define read fake_read
#define close fake_close
#define time fake_time
#include "../src/console.c"
#undef time
#undef close
#undef read
#undef poll
#undef send
#undef connect
#undef socket

static console_state state;
static void run_case(const char *name, const char *command, int duration,
                     int cut_at, int success, int expected_elapsed) {
    simulated_seconds = 0; completion_after = duration; disconnect_after = cut_at;
    finished_reply = 0; reads = sends = 0; sent_script[0] = 0;
    console_init(&state, "/MOCK-NO-PRINTER-SOCKET");
    snprintf(state.command, sizeof(state.command), "%s", command);
    state.busy = 1;
    console_worker(&state);
    assert(state.completed && !state.busy && state.success == success);
    assert(simulated_seconds == expected_elapsed && sends == 2 && reads > 0);
    assert(strstr(sent_script, "SAVE_CONFIG") == NULL);
    if (success) {
        assert(finished_reply && strstr(state.output, "\"result\":\"completed\""));
        assert(strstr(state.output, "pid_Kp=22.1"));
        assert(!strstr(state.output, "command timed out"));
    } else {
        assert(!finished_reply && !strstr(state.output, "\"result\":\"completed\""));
        assert(strstr(state.output, "Console connection ended or command timed out"));
    }
    assert(state.output_len < CONSOLE_OUTPUT_MAX - 1);
    console_destroy(&state);
    printf("PASS PID_TIMEOUT=%s simulated_seconds=%ld\n", name, (long)simulated_seconds);
}

int main(int argc, char **argv) {
    static const char bed[] = "PID_CALIBRATE HEATER=heater_bed TARGET=60.0\nTURN_OFF_HEATERS";
    static const char nozzle[] = "PID_CALIBRATE HEATER=extruder TARGET=200.0\nTURN_OFF_HEATERS";
    if (argc == 2 && !strcmp(argv[1], "--expect-original-failure")) {
        run_case("original_bed_times_out_before_result", bed, 1200, 0, 0, 900);
        puts("ORIGINAL_BED_PID_TIMEOUT_REPRODUCED");
        return 0;
    }
    const char *only = argc == 2 && !strncmp(argv[1], "--case=", 7) ? argv[1] + 7 : NULL;
    assert(argc == 1 || only);
    const struct {const char *name, *command; int duration, cut_at, success, elapsed;} cases[] = {
        {"bed_short", bed, 120, 0, 1, 120},
        {"bed_twenty_minutes", bed, 1200, 0, 1, 1200},
        {"bed_result_before_thirty_minutes", bed, 1799, 0, 1, 1799},
        {"bed_thirty_minute_bound_retained", bed, 1801, 0, 0, 1800},
        {"hotend_short_unchanged", nozzle, 120, 0, 1, 120},
        {"hotend_fifteen_minute_bound_unchanged", nozzle, 1200, 0, 0, 900},
        {"other_console_fifteen_minute_bound_unchanged", "M105", 1200, 0, 0, 900},
        {"bed_disconnection_still_fails", bed, 1200, 600, 0, 600},
    };
    int matched = 0;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        if (only && strcmp(only, cases[i].name)) continue;
        run_case(cases[i].name, cases[i].command, cases[i].duration,
                 cases[i].cut_at, cases[i].success, cases[i].elapsed);
        matched++;
    }
    assert(matched > 0);
    puts("BED_PID_CONSOLE_TIMEOUT_NEW_CASES_PASSED");
    return 0;
}
