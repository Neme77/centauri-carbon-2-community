/* POST /api/clock (src/clock_sync.h): the printer clock is set from a browser only when it is clearly wrong (1970 after a
 * boot without internet), the time sent is plausible and the printer is idle; a clock that is already right never moves.
 * The clock of the host is never touched: the test replaces the functions that read and set it. */
#ifndef CC2_COMMUNITY_FIRMWARE_VERSION
#define CC2_COMMUNITY_FIRMWARE_VERSION "4.4"
#endif
#define main cc2_application_main
#include "../src/main.c"
#undef main
#include <assert.h>

static long long fake_now;
static long long fake_set_ms = -1;
static int fake_set_fails;
static long long fake_clock(void) { return fake_now; }
static int fake_set(long long ms) {
    if (fake_set_fails) { errno = EPERM; return -1; }
    fake_set_ms = ms;
    fake_now = ms / 1000;
    return 0;
}

/* Sends `body` to POST /api/clock and returns the HTTP status; the reply text is left in `reply`. */
static char reply[1024];
static int ask(const char *body, mqtt_client *mqtt, console_state *console) {
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    clock_sync_response(pair[0], mqtt, console, body, strlen(body));
    assert(!close(pair[0]));
    size_t used = 0;
    ssize_t count;
    while ((count = read(pair[1], reply + used, sizeof(reply) - 1 - used)) > 0) used += (size_t)count;
    assert(count == 0 && !close(pair[1]));
    reply[used] = 0;
    int status = 0;
    assert(sscanf(reply, "HTTP/1.1 %d", &status) == 1);
    return status;
}

int main(void) {
    clock_sync_now = fake_clock;
    clock_sync_set = fake_set;
    const long long browser = 1765411200123LL; /* 2025-12-11, before the floor: implausible */
    const long long today = 1796947200456LL;   /* 2026-12-11 00:00:00.456 UTC */

    /* The decision alone. */
    assert(clock_sync_decide(CLOCK_SYNC_FLOOR, today) == CLOCK_SYNC_VALID);
    assert(clock_sync_decide(CLOCK_SYNC_FLOOR + 5, 0) == CLOCK_SYNC_VALID); /* a right clock never moves, even backwards */
    assert(clock_sync_decide(120, today) == CLOCK_SYNC_SET);
    assert(clock_sync_decide(120, browser) == CLOCK_SYNC_IMPLAUSIBLE);
    assert(clock_sync_decide(120, -1) == CLOCK_SYNC_IMPLAUSIBLE);
    assert(clock_sync_decide(120, (CLOCK_SYNC_FLOOR + CLOCK_SYNC_SPAN + 1) * 1000) == CLOCK_SYNC_IMPLAUSIBLE);

    /* The body: decimal milliseconds and white space only. */
    assert(clock_sync_parse("1796947200456", strlen("1796947200456")) == today);
    assert(clock_sync_parse(" 1796947200456\r\n", strlen(" 1796947200456\r\n")) == today);
    assert(clock_sync_parse("", strlen("")) == -1);
    assert(clock_sync_parse("-5", strlen("-5")) == -1);
    assert(clock_sync_parse("17969e3", strlen("17969e3")) == -1);
    assert(clock_sync_parse("{\"now\":1}", strlen("{\"now\":1}")) == -1);
    assert(clock_sync_parse("99999999999999999999999999", strlen("99999999999999999999999999")) == -1);

    mqtt_client mqtt = {0};
    console_state console = {0};
    assert(!pthread_mutex_init(&console.lock, NULL));
    mqtt.connected = mqtt.registered = mqtt.have_machine_status = 1;
    mqtt.machine_status = 1;
    mqtt.last_message = time(NULL);

    /* A clock that is already right: nothing is set, whatever is sent. */
    fake_now = CLOCK_SYNC_FLOOR + 1000;
    assert(clock_sync_clock_valid());
    assert(ask("1796947200456", &mqtt, &console) == 200 && strstr(reply, "\"clock\":\"valid\"") && fake_set_ms == -1);
    assert(ask("garbage", &mqtt, &console) == 200 && fake_set_ms == -1);

    /* 1970 after a boot without internet. */
    fake_now = 95;
    assert(!clock_sync_clock_valid()); /* GET /api/health reports "clock_valid":false */
    assert(ask("garbage", &mqtt, &console) == 400 && fake_set_ms == -1);
    assert(ask("1765411200123", &mqtt, &console) == 400 && fake_set_ms == -1);
    /* Not idle: printing, no fresh report from the printer service, or a session of this service. */
    mqtt.machine_status = 2;
    assert(ask("1796947200456", &mqtt, &console) == 409 && fake_set_ms == -1);
    mqtt.machine_status = 1;
    mqtt.last_message = time(NULL) - 16;
    assert(ask("1796947200456", &mqtt, &console) == 409 && fake_set_ms == -1);
    mqtt.last_message = time(NULL);
    console.busy = 1;
    assert(ask("1796947200456", &mqtt, &console) == 409 && fake_set_ms == -1);
    console.busy = 0;
    mqtt.connected = 0;
    assert(ask("1796947200456", &mqtt, &console) == 409 && fake_set_ms == -1);
    mqtt.connected = 1;
    /* The system refuses. */
    fake_set_fails = 1;
    assert(ask("1796947200456", &mqtt, &console) == 500 && fake_set_ms == -1);
    fake_set_fails = 0;
    /* Idle: set to the millisecond, once. */
    assert(ask("1796947200456\n", &mqtt, &console) == 200 && strstr(reply, "\"clock\":\"set\""));
    assert(fake_set_ms == today && fake_now == today / 1000);
    assert(clock_sync_clock_valid());
    assert(strstr(reply, "\"now\":1796947200"));
    fake_set_ms = -1;
    assert(ask("1796947300000", &mqtt, &console) == 200 && strstr(reply, "\"clock\":\"valid\"") && fake_set_ms == -1);
    puts("PASS clock from a browser: only a wrong clock, a plausible time and an idle printer; set once");
    return 0;
}
