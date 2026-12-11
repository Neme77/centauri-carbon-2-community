/* POST /api/clock: the printer clock from a browser.
 *
 * Without internet the printer never gets the time (no NTP, no battery clock): it starts at 1970 on every boot, and the
 * files uploaded or imported then get a 1970 date, which the Files page cannot order (they end up after every dated
 * file). A browser that opens CC2 Control knows the time: GET /api/health reports "clock_valid", and only when it is
 * false the page sends its time (milliseconds since 1970, plain text) and this sets the system clock, only when
 * - the printer clock is clearly wrong: before CLOCK_SYNC_FLOOR, a date this code cannot have been built before; a
 *   clock that NTP or a browser already set is never moved again, forwards or backwards;
 * - the time sent is plausible: from CLOCK_SYNC_FLOOR to 40 years later, and no later than the system clock can hold
 *   (2038-01-19 with the printer's 32-bit time_t); a browser with a wrong clock of its own, or a broken request,
 *   changes nothing;
 * - the printer is idle: the printer service reports idle within 15 s, no session of this service runs and no screw
 *   adjustment is under way (session, quick measurement, bed hold time); the dispatcher has already refused the request
 *   during maintenance, an update, a calibration and the like.
 * The clock only ever moves forward from 1970, and only once per boot. Files dated before it keep their date.
 * Replies: 200 {"clock":"valid"} (nothing to do) or {"clock":"set"}, 400 for an implausible time, 409 when the printer
 * is not idle (the page asks again later), 500 when the system refuses to set the clock. */
#ifndef CC2_CLOCK_SYNC_H
#define CC2_CLOCK_SYNC_H

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CLOCK_SYNC_FLOOR 1767225600LL /* 2026-01-01 00:00:00 UTC */
#define CLOCK_SYNC_SPAN (40LL * 366 * 86400)
/* The latest second the system clock can hold. The printer's ARM toolchain (arm-linux-gnueabihf, glibc, built without
 * _TIME_BITS=64) has a 32-bit time_t, which ends on 2038-01-19 03:14:07 UTC: a later time would wrap around to 1901
 * when cast, so it is refused like any other implausible time. A 64-bit time_t keeps the 40-year span. */
#define CLOCK_SYNC_TIME_MAX (sizeof(time_t) >= 8 ? CLOCK_SYNC_FLOOR + CLOCK_SYNC_SPAN : 2147483647LL)

enum { CLOCK_SYNC_VALID, CLOCK_SYNC_SET, CLOCK_SYNC_IMPLAUSIBLE };

/* What to do with the printer clock `now` (seconds) and a browser time `proposed_ms` (milliseconds), when the system
 * clock holds at most `max_seconds` (CLOCK_SYNC_TIME_MAX; the tests pass the 32-bit limit on a 64-bit host). */
static int clock_sync_decide_within(long long now, long long proposed_ms, long long max_seconds) {
    if (now >= CLOCK_SYNC_FLOOR) return CLOCK_SYNC_VALID;
    long long seconds = proposed_ms / 1000;
    if (proposed_ms < 0 || seconds < CLOCK_SYNC_FLOOR || seconds > CLOCK_SYNC_FLOOR + CLOCK_SYNC_SPAN || seconds > max_seconds)
        return CLOCK_SYNC_IMPLAUSIBLE;
    return CLOCK_SYNC_SET;
}
static int clock_sync_decide(long long now, long long proposed_ms) {
    return clock_sync_decide_within(now, proposed_ms, CLOCK_SYNC_TIME_MAX);
}

/* The body: decimal milliseconds, nothing else but surrounding white space. -1 when it is not that. */
static long long clock_sync_parse(const char *body, size_t len) {
    char text[32];
    size_t start = 0, end = len;
    while (start < end && (body[start] == ' ' || body[start] == '\t' || body[start] == '\r' || body[start] == '\n')) start++;
    while (end > start && (body[end - 1] == ' ' || body[end - 1] == '\t' || body[end - 1] == '\r' || body[end - 1] == '\n')) end--;
    if (end == start || end - start >= sizeof(text)) return -1;
    for (size_t i = start; i < end; i++) if (body[i] < '0' || body[i] > '9') return -1;
    memcpy(text, body + start, end - start);
    text[end - start] = 0;
    errno = 0;
    char *stop = NULL;
    long long value = strtoll(text, &stop, 10);
    return errno || !stop || *stop ? -1 : value;
}

static long long clock_sync_now_real(void) { return (long long)time(NULL); }
static int clock_sync_set_real(long long ms) {
    struct timespec ts = {.tv_sec = (time_t)(ms / 1000), .tv_nsec = (long)(ms % 1000) * 1000000L};
    if ((long long)ts.tv_sec != ms / 1000) { /* never reached after clock_sync_decide: no wrap-around to 1901 */
        errno = EOVERFLOW;
        return -1;
    }
    return clock_settime(CLOCK_REALTIME, &ts);
}
/* Replaced by the tests: a host test must not move the clock of the machine it runs on. */
static long long (*clock_sync_now)(void) = clock_sync_now_real;
static int (*clock_sync_set)(long long ms) = clock_sync_set_real;

/* Reported by GET /api/health as "clock_valid": the page sends its time only when this is false, so a printer whose
 * clock is right never gets a request (and a page that only looks sends nothing). */
static int clock_sync_clock_valid(void) { return clock_sync_now() >= CLOCK_SYNC_FLOOR; }

static void clock_sync_reply(int fd, int code, const char *status, const char *clock, const char *error, long long now) {
    char reply[256];
    if (error)
        snprintf(reply, sizeof(reply), "{\"clock\":\"%s\",\"error\":\"%s\",\"now\":%lld}\n", clock, error, now);
    else
        snprintf(reply, sizeof(reply), "{\"clock\":\"%s\",\"now\":%lld}\n", clock, now);
    respond(fd, code, status, "application/json; charset=utf-8", reply, strlen(reply));
}

/* Idle enough to move the clock: the printer service reports idle within 15 s, no session or job of this service runs
 * (app_update_local_idle), and nothing of the screw adjustment is under way. Between two screw measurements the
 * printer reports idle and the console is free, but a screw session, a queued or running quick measurement, its bed
 * hold time or the heaters-off that ends a session still measure time; the clock waits for them (409, asked again). */
static int clock_sync_printer_idle(const mqtt_client *mqtt, console_state *console) {
    return gcode_idle_for_mutation(mqtt) && app_update_local_idle(console) && !control_screws_session_active() &&
        !control_screws_measuring() && !control_screws_heaters_off_pending() && !screws_soak_active();
}

static void clock_sync_response(int fd, const mqtt_client *mqtt, console_state *console, const char *body, size_t body_len) {
    long long now = clock_sync_now(), proposed = clock_sync_parse(body, body_len);
    int decision = clock_sync_decide(now, proposed);
    if (decision == CLOCK_SYNC_VALID) {
        clock_sync_reply(fd, 200, "OK", "valid", NULL, now);
    } else if (decision == CLOCK_SYNC_IMPLAUSIBLE) {
        clock_sync_reply(fd, 400, "Bad Request", "unchanged", "The time sent is not plausible", now);
    } else if (!clock_sync_printer_idle(mqtt, console)) {
        clock_sync_reply(fd, 409, "Conflict", "unchanged", "The printer is not idle", now);
    } else if (clock_sync_set(proposed)) {
        fprintf(stderr, "Clock: setting the time from a browser failed (%s)\n", strerror(errno));
        clock_sync_reply(fd, 500, "Internal Server Error", "unchanged", "The system refused to set the clock", now);
    } else {
        fprintf(stderr, "Clock: set from a browser, %lld -> %lld\n", now, proposed / 1000);
        clock_sync_reply(fd, 200, "OK", "set", NULL, clock_sync_now());
    }
}

#endif
