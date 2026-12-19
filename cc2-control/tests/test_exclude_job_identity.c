/* Issue #468: original report/reproduction by @jcswearingin0515-glitch.
 * Socketpair-only regression; no printer process or transport is started. */
#define main cc2_product_main_not_run
#include "../src/main.c"
#undef main
#include <assert.h>

static pthread_mutex_t peer_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned list_queries, status_queries;
static const char *definitions = "[{\"name\":\"A\"},{\"name\":\"B\"}]";
static const char *current = "\"old-job\"";

static void *peer(void *arg) {
    int fd = *(int *)arg;
    for (;;) {
        char request[1024]; size_t used = 0;
        while (!used || request[used - 1] != 3) {
            ssize_t n = recv(fd, request + used, sizeof(request) - 1 - used, 0);
            if (n <= 0) return NULL;
            used += (size_t)n; assert(used < sizeof(request) - 1);
        }
        request[used] = 0;
        char *id_text = strstr(request, "\"id\":"); assert(id_text);
        unsigned long id = strtoul(id_text + 5, NULL, 10);
        char reply[2048]; int length;
        pthread_mutex_lock(&peer_lock);
        if (strstr(request, "excluded_objects")) {
            status_queries++;
            length = snprintf(reply, sizeof(reply), "{\"id\":%lu,\"result\":{\"status\":{\"exclude_object\":{\"excluded_objects\":[],\"current_object\":%s}}}}\003", id, current);
        } else {
            list_queries++;
            length = snprintf(reply, sizeof(reply), "{\"id\":%lu,\"result\":{\"status\":{\"exclude_object\":{\"objects\":%s}}}}\003", id, definitions);
        }
        pthread_mutex_unlock(&peer_lock);
        assert(length > 0 && (size_t)length < sizeof(reply));
        assert(send_all(fd, reply, (size_t)length) == 0);
    }
}

static void counts(unsigned *list, unsigned *status) {
    pthread_mutex_lock(&peer_lock); *list = list_queries; *status = status_queries; pthread_mutex_unlock(&peer_lock);
}

static int fetch(mqtt_client *mqtt, char *body, size_t capacity) {
    int pair[2]; assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    exclude_objects_response(pair[0], mqtt); close(pair[0]);
    char reply[4096]; size_t used = 0; ssize_t n;
    while ((n = recv(pair[1], reply + used, sizeof(reply) - 1 - used, 0)) > 0) used += (size_t)n;
    close(pair[1]); reply[used] = 0;
    const char *payload = strstr(reply, "\r\n\r\n"); assert(payload);
    snprintf(body, capacity, "%s", payload + 4); return atoi(reply + 9);
}

static void fresh(void) {
    telemetry.ready = 1; clock_gettime(CLOCK_MONOTONIC, &telemetry.last_rx);
    telemetry.have_excluded_objects = telemetry.have_current_object = 1;
    snprintf(telemetry.excluded_objects, sizeof(telemetry.excluded_objects), "[]");
    snprintf(telemetry.current_object, sizeof(telemetry.current_object), "\"A\"");
}

int main(void) {
    int pair[2], idle[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0 && socketpair(AF_UNIX, SOCK_STREAM, 0, idle) == 0);
    object_query_fd = pair[0]; assert(fcntl(object_query_fd, F_SETFL, O_NONBLOCK) == 0);
    pthread_t thread; assert(pthread_create(&thread, NULL, peer, &pair[1]) == 0);
    uds_init(&telemetry); telemetry.fd = idle[0]; telemetry.have_print_state = 1;
    snprintf(telemetry.print_state, sizeof(telemetry.print_state), "printing");
    mqtt_client mqtt; memset(&mqtt, 0, sizeof(mqtt));
    mqtt.connected = mqtt.registered = mqtt.have_machine_status = 1;
    mqtt.machine_status = 2; mqtt.last_message = time(NULL); mqtt.job_starts = 1;
    snprintf(mqtt.filename, sizeof(mqtt.filename), "cube.gcode");
    snprintf(mqtt.uuid, sizeof(mqtt.uuid), "job-one");
    snprintf(mqtt.print_state, sizeof(mqtt.print_state), "printing");
    fresh(); object_preview_follow(&mqtt, &telemetry);
    char body[4096]; unsigned list, status;
    assert(fetch(&mqtt, body, sizeof(body)) == 200 && strstr(body, "\"name\":\"A\""));
    telemetry.last_rx.tv_sec -= 10;
    assert(fetch(&mqtt, body, sizeof(body)) == 200 && strstr(body, "old-job"));
    counts(&list, &status); assert(list == 1 && status == 1);

    const char *labels[] = {"job counter", "UUID", "native job reset", "native reconnect", "MQTT reconnect", "filename"};
    char next_definitions[128], next_current[32], expected[32];
    for (unsigned i = 0; i < 6; i++) {
        switch (i) {
            case 0: mqtt.job_starts++; break;
            case 1: snprintf(mqtt.uuid, sizeof(mqtt.uuid), "job-two"); break;
            case 2: telemetry.job_resets++; break;
            case 3: telemetry.connections++; break;
            case 4: mqtt.mqtt_connections++; break;
            case 5: snprintf(mqtt.filename, sizeof(mqtt.filename), "next.gcode"); break;
        }
        snprintf(next_definitions, sizeof(next_definitions), "[{\"name\":\"%c\"}]", 'C' + (int)i);
        snprintf(next_current, sizeof(next_current), "\"current-%u\"", i);
        snprintf(expected, sizeof(expected), "\"name\":\"%c\"", 'C' + (int)i);
        pthread_mutex_lock(&peer_lock); definitions = next_definitions; current = next_current; pthread_mutex_unlock(&peer_lock);
        object_preview_follow(&mqtt, &telemetry);
        exclude_objects_asked_ms = monotonic_ms();
        /* A job boundary must not return old definitions or bypass the 5 s cap. */
        assert(fetch(&mqtt, body, sizeof(body)) == 503 && !strstr(body, "\"objects\""));
        counts(&list, &status); assert(list == i + 1 && status == i + 1);
        exclude_objects_asked_ms -= 5001;
        assert(fetch(&mqtt, body, sizeof(body)) == 200 && strstr(body, expected) && strstr(body, next_current));
        assert(!strstr(body, "old-job") && !strstr(body, "\"name\":\"A\""));
        counts(&list, &status); assert(list == i + 2 && status == i + 2);
        for (unsigned repeat = 0; repeat < 3; repeat++) assert(fetch(&mqtt, body, sizeof(body)) == 200);
        counts(&list, &status); assert(list == i + 2 && status == i + 2);
        printf("PASS exclude caches: %s resets definitions and fallback, preserves request bounds\n", labels[i]);
    }
    /* A failed query for a new job must not resurrect the previous map. */
    mqtt.job_starts++;
    pthread_mutex_lock(&peer_lock); definitions = "invalid-json"; pthread_mutex_unlock(&peer_lock);
    exclude_objects_asked_ms -= 5001;
    assert(fetch(&mqtt, body, sizeof(body)) == 503 && !strstr(body, "\"objects\""));
    object_query_close(); assert(pthread_join(thread, NULL) == 0);
    close(pair[1]); close(idle[0]); close(idle[1]);
    puts("PASS new-job query failure keeps the old object map unavailable");
    return 0;
}
