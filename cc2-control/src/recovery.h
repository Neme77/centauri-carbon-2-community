/* Included by main.c: all state is owned by the HTTP/main loop except the
 * atomic M112 latch written by the console worker. No shell or SSH is used. */
static console_state *recovery_console;
static int reboot_pending;
static int dump_recovery_required;
static mqtt_client *dump_reboot_mqtt;
static pid_t reboot_pid;
static int reboot_launched;
static time_t reboot_due;
static const char *reboot_error = "none";

static pid_t launch_printer_reboot(void) {
    pid_t child = fork();
    if (child != 0) return child;
    /* Do not leave inherited HTTP/MQTT/UDS sockets open in the reboot utility. */
    for (int fd = 3; fd < FD_SETSIZE; ++fd) close(fd);
    execl("/sbin/reboot", "reboot", (char *)NULL);
    execl("/bin/reboot", "reboot", (char *)NULL);
    execl("/bin/busybox", "busybox", "reboot", (char *)NULL);
    _exit(127);
}
static pid_t (*reboot_launcher)(void) = launch_printer_reboot;
/* Optional last check before a requested reboot starts (plates.h: the printer must still be idle). */
static int (*reboot_guard)(void);

static int recovery_available(void) {
    return dump_recovery_required || (recovery_console && atomic_load(&recovery_console->emergency_sent));
}

static int recovery_print_state_active(const char *state) {
    return state && (!strcmp(state,"printing") || !strcmp(state,"paused"));
}

static int native_job_active(void) {
    return recovery_print_state_active(uds_recent_print_state(&telemetry)) ||
           recovery_print_state_active(uds_print_state(&telemetry));
}

enum { DUMP_JOB_ACTIVE = 1, DUMP_JOB_UNKNOWN };
#define DUMP_JOB_UNKNOWN_MESSAGE "Job state unknown. Check MQTT telemetry and retry. Emergency stop remains available."

static int dump_recovery_job_active(mqtt_client *mqtt, const console_state *console) {
    if (console && atomic_load(&console->emergency_sent)) return 0;
    if (native_job_active()) return DUMP_JOB_ACTIVE;
    time_t now=time(NULL);
    if(!mqtt)return 0;
    int live=mqtt_job_session_live(mqtt,now);
    /* Missing or rejected telemetry cannot establish that a cached job ended. */
    if(!live&&(mqtt->job_status_active||mqtt->job_state_active)){
        mqtt_refresh_motion_snapshot(mqtt);
        return DUMP_JOB_UNKNOWN;
    }
    return (mqtt->job_status_active||mqtt_job_state_active(mqtt,now)) ? DUMP_JOB_ACTIVE : 0;
}

static int telemetry_socket_pending(int fd) {
    if(fd<0)return 0;
    char byte;
    ssize_t count=recv(fd,&byte,1,MSG_DONTWAIT|MSG_PEEK);
    return count>0||(count<0&&errno==EINTR);
}

static int telemetry_backlogged(const mqtt_client *mqtt) {
    return telemetry.used||telemetry_socket_pending(telemetry.fd)||
        (mqtt&&(mqtt->input_len||mqtt->large||mqtt->discard_remaining||
                (mqtt->connected&&telemetry_socket_pending(mqtt->fd))));
}

static int dump_recovery_backlogged(const mqtt_client *mqtt, const console_state *console) {
    return !(console&&atomic_load(&console->emergency_sent))&&telemetry_backlogged(mqtt);
}

enum { DUMP_REBOOT_BACKLOG_SECONDS=5 };

static time_t recovery_clock(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec;
}

static void recovery_tick(void) {
    if (!reboot_pending) return;
    if (!reboot_launched && recovery_clock() >= reboot_due) {
        int active_job = dump_reboot_mqtt && dump_recovery_job_active(dump_reboot_mqtt,recovery_console);
        int backlogged = dump_reboot_mqtt && dump_recovery_backlogged(dump_reboot_mqtt,recovery_console);
        if (!active_job && backlogged && recovery_clock() < reboot_due+DUMP_REBOOT_BACKLOG_SECONDS) return;
        dump_reboot_mqtt = NULL;
        if (active_job || backlogged || (reboot_guard && !reboot_guard())) {
            reboot_guard = NULL; reboot_pending = 0; reboot_error = "printer_busy";
            return;
        }
        reboot_launched=1;
        reboot_pid = reboot_launcher();
        if (reboot_pid < 0) {
            reboot_pid = 0; reboot_pending = 0; reboot_error = "launch_failed";
        }
    } else if (reboot_pid > 0) {
        int status;
        pid_t result = waitpid(reboot_pid, &status, WNOHANG);
        if (result == reboot_pid || (result < 0 && errno != EINTR)) {
            /* A successful utility may return before the system goes down.
             * Keep the button locked; only a failed launch permits a retry. */
            if (result < 0 || !WIFEXITED(status) || WEXITSTATUS(status)) {
                reboot_pending = 0; reboot_error = "reboot_failed";
            }
            reboot_pid = 0;
        }
    }
}

static void recovery_reboot_response(int fd, const char *body, size_t length, mqtt_client *mqtt) {
    static const char confirmation[] = "REBOOT_AFTER_EMERGENCY";
    const char *reply;
    int status, job;
    if (length != sizeof(confirmation)-1 || memcmp(body,confirmation,length)) {
        status=400; reply="{\"error\":\"Explicit reboot confirmation required\"}\n";
    } else if (!recovery_available() || reboot_pending) {
        status=409; reply="{\"error\":\"Reboot requires an emergency stop or unconfirmed filament motion, and no pending reboot\"}\n";
    } else if (dump_recovery_required && (job=dump_recovery_job_active(mqtt,recovery_console))) {
        status=409; reply=job==DUMP_JOB_UNKNOWN?
            "{\"error\":\"" DUMP_JOB_UNKNOWN_MESSAGE "\"}\n":"{\"error\":\"Printer is printing or paused\"}\n";
    } else {
        dump_reboot_mqtt=dump_recovery_required?mqtt:NULL;
        reboot_pending=1; reboot_launched=0; reboot_due=recovery_clock()+2; reboot_error="none";
        status=202; reply="{\"accepted\":true,\"reboot_pending\":true}\n";
    }
    respond(fd,status,status==202?"Accepted":status==400?"Bad Request":"Conflict",
            "application/json; charset=utf-8",reply,strlen(reply));
}
