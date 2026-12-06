/* Issue #468, reported/reproduced by @jcswearingin0515-glitch.
 * Exercise the real control handler with only its final queue boundary stubbed. */
#define console_start exclude_test_console_start
#define main cc2_product_main_not_run
#include "../src/main.c"
#undef main
#undef console_start
#include <assert.h>

static unsigned queued;
static char queued_script[700];
int exclude_test_console_start(console_state *state, const char *command, char *reason, size_t capacity) {
    (void)state; (void)reason; (void)capacity;
    snprintf(queued_script, sizeof(queued_script), "%s", command); queued++; return 0;
}

static int invoke(console_state *console, mqtt_client *mqtt) {
    int pair[2]; assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    const char *action = "object:exclude:part_A";
    control_response(pair[0], console, mqtt, action, strlen(action)); close(pair[0]);
    char reply[4096]; size_t used = 0; ssize_t n;
    while ((n = recv(pair[1], reply + used, sizeof(reply) - 1 - used, 0)) > 0) used += (size_t)n;
    close(pair[1]); reply[used] = 0; assert(used >= 12); return atoi(reply + 9);
}

int main(void) {
    console_state console; memset(&console, 0, sizeof(console));
    assert(pthread_mutex_init(&console.lock, NULL) == 0); uds_init(&telemetry);
    const char *labels[] = {"fresh print", "disconnected", "unregistered", "stale", "missing time", "future time", "unknown state", "idle", "other machine state"};
    for (unsigned i = 0; i < sizeof(labels) / sizeof(labels[0]); i++) {
        mqtt_client mqtt; memset(&mqtt, 0, sizeof(mqtt));
        mqtt.connected = mqtt.registered = mqtt.have_machine_status = 1;
        mqtt.machine_status = 2; mqtt.last_message = time(NULL);
        switch (i) {
            case 1: mqtt.connected = 0; break;
            case 2: mqtt.registered = 0; break;
            case 3: mqtt.last_message -= 60; break;
            case 4: mqtt.last_message = 0; break;
            case 5: mqtt.last_message += 60; break;
            case 6: mqtt.have_machine_status = 0; break;
            case 7: mqtt.machine_status = 1; break;
            case 8: mqtt.machine_status = 3; break;
        }
        queued = 0; queued_script[0] = 0;
        assert(invoke(&console, &mqtt) == (i ? 409 : 202));
        assert(queued == (i ? 0U : 1U));
        if (!i) assert(strcmp(queued_script, "EXCLUDE_OBJECT NAME=\"part_A\"") == 0);
        printf("PASS object exclusion API: %s\n", labels[i]);
    }
    char script[700], reason[256];
    assert(!control_build_script("object:exclude:part_A", NULL, script, sizeof(script), reason, sizeof(reason)));
    assert(pthread_mutex_destroy(&console.lock) == 0);
    puts("PASS object exclusion refuses missing telemetry without queueing a command");
    return 0;
}
