#ifndef CC2_MQTT_H
#define CC2_MQTT_H

#include <stddef.h>
#include <time.h>

/* Replies addressed to this client that exceed input[] (the print history can)
 * are assembled on the heap up to this size; larger ones are drained as before. */
#define MQTT_REPLY_MAX (256U * 1024U)

typedef struct {
    struct timespec received;
    unsigned long native_connection; /* Zero for MQTT reports. */
    int status;
} cc2_stop_report;

typedef struct {
    int fd;
    struct print_events *events;
    unsigned char input[16384+1]; /* One terminator for bounded text readers. */
    size_t input_len;
    size_t discard_remaining;
    unsigned long oversized_packets, oversized_snapshots;
    time_t last_connect_attempt;
    time_t last_message;
    time_t motion_status_at, motion_temperature_at, motion_target_at;
    time_t motion_position_at[3];
    time_t motion_snapshot_at, job_telemetry_at;
    time_t job_status_at, job_state_at;
    int job_status_active, job_state_active, job_state_current, native_job_active;
    time_t last_ping;
    time_t last_app_ping; /* CC2 application-level heartbeat, separate from MQTT PINGREQ */
    time_t app_ping_pending_since;
    unsigned long registration_recoveries;
    unsigned long messages;
    unsigned long info_responses;
    unsigned long received_publishes, skipped_requests, skipped_request_bytes;
    int connected;
    int registered;
    int register_sent;
    long long snapshot_wait_until_ms;
    time_t last_registration_request;
    time_t last_snapshot_request;
    unsigned int registration_attempts;
    unsigned int snapshot_request_attempts;
    int have_extruder_temp, have_extruder_target;
    int have_bed_temp, have_bed_target;
    int have_chamber_temp;
    int have_controller_fan, have_heater_fan, have_part_fan, have_aux_fan, have_box_fan;
    int have_machine_status, have_progress, have_sub_status;
    int have_position, have_speed, have_speed_mode;
    int machine_status, progress, sub_status, sub_status_reason;
    cc2_stop_report stop_report;
    int print_enabled, current_layer, total_layers, have_total_layers;
    int filament_detect_enabled, filament_detected;
    int camera, u_disk, led_status;
    long print_duration, remaining_time, total_duration;
    double extruder_temp, extruder_target;
    double bed_temp, bed_target;
    double chamber_temp;
    double controller_fan, heater_fan, part_fan, aux_fan, box_fan;
    double x, y, z, move_speed;
    int speed_mode;
    char filename[256];
    char print_state[64];
    char uuid[128];
    char last_job_uuid[128]; /* the last non-empty job uuid seen; a different one means a new print */
    unsigned long job_starts; /* new prints told by that uuid (update_state) */
    char homed_axes[16];
    char username[64];
    char password[128];
    char topic[160];
    char serial[64];
    char config_path[256];
    int serial_persisted;
    time_t last_serial_discovery;
    unsigned int serial_discovery_attempts;
    char client_id[64];
    char snapshot[12288];
    size_t snapshot_len;
    char diagnostic[32768];
    size_t diagnostic_len;
    int canvas_uds_ready;
    char canvas_uds_snapshot[4096];
    size_t canvas_uds_snapshot_len;
    char canvas_snapshot[8192];
    size_t canvas_snapshot_len;
    unsigned long canvas_revision; /* counts captured snapshots, so readers can tell a new one */
    time_t last_canvas_request;
    time_t canvas_watch_until;
    time_t canvas_material_read_at;
    unsigned int canvas_request_attempts;
    int canvas_discovery_complete;
    /* Automatic discovery budget survives transport reconnects; Sync rearms it. */
    unsigned int automatic_registration_attempts, automatic_snapshot_attempts, automatic_canvas_attempts;
    /* A separate, finite read-only fallback for native standby. Never refill on reconnect. */
    unsigned int standby_attempts;
    time_t standby_pong_at, last_snapshot_attempt_mono;
    unsigned long mqtt_connections;
    time_t discovery_ready_at;
    int canvas_active_tray_id;
    int have_canvas_active_tray;
    int canvas_direct_known,canvas_direct_active,canvas_head_loaded,canvas_direct_idle;
    double external_temperature;
    int external_verified; /* One native readback, scoped to the current protected request. */
    /* Publishing a request is not acceptance: the printer answers on
     * <client>/api_response with result.error_code. Last non-zero code: */
    int reply_error_method, reply_error_code;
    unsigned long reply_errors;
    time_t reply_error_time;
    /* canvas_info.auto_refill: full 2005 replies carry it, status deltas may not. */
    int auto_refill, have_auto_refill;
    int canvas_refresh_due, auto_refill_probed;
    /* Latest successful 1036 (print task history) reply to our own request. */
    char *history;
    size_t history_len;
    int history_error;
    time_t history_received, history_requested;
    int history_refresh_due;
    /* 1051 is acknowledged at once; rendering then runs in machine state 12. */
    time_t timelapse_requested;
    int timelapse_rendering;
    unsigned long oversized_replies;
    unsigned char *large;
    time_t history_delete_requested;
    unsigned long print_config_id, print_config_reply_id;
    int print_config_error;
    unsigned long light_request_id, light_reply_id;
    int light_error;
    size_t large_len, large_need;
    unsigned char large_flags;
} mqtt_client;

/* Read-side experimental overlay only; transport ownership and MQTT cache stay unchanged. */
static inline const char *mqtt_canvas_snapshot(const mqtt_client *c,size_t *length){
    if(c->canvas_uds_ready){*length=c->canvas_uds_snapshot_len;return c->canvas_uds_snapshot;}
    *length=c->canvas_snapshot_len;return c->canvas_snapshot;
}

void mqtt_init(mqtt_client *client);
int mqtt_load_config(mqtt_client *client, const char *path);
int mqtt_connect_local(mqtt_client *client);
void mqtt_close(mqtt_client *client);
int mqtt_process(mqtt_client *client);
void mqtt_tick(mqtt_client *client);
int mqtt_request_canvas(mqtt_client *client);
int mqtt_sync_canvas(mqtt_client *client);
size_t mqtt_discovery_diagnostic(const mqtt_client *client, char *out, size_t capacity);
int mqtt_set_auto_refill(mqtt_client *client, int enabled);
/* Start one native light request without waiting for its reply. Zero means failure. */
unsigned long mqtt_begin_light(mqtt_client *client, int enabled);
int mqtt_set_light(mqtt_client *client, int enabled);
int mqtt_request_history(mqtt_client *client);
int mqtt_delete_history(mqtt_client *client, const char *params);
int mqtt_prepare_timelapse(mqtt_client *client, int enabled);
int mqtt_generate_timelapse(mqtt_client *client, const char *url);
int mqtt_start_print(mqtt_client *client, const char *storage_media, const char *filename,
                     const int *tools, const int *trays, size_t slot_count,
                     char print_layout, int bedlevel_force, int timelapse);

/* CC2 print stop is a sub-status, independent of print_stats.state. */
enum { CC2_STATUS_STOPPING = 2503, CC2_STATUS_STOP_COMPLETE = 2504 };
static inline int cc2_stop_settled(double status) {
    return status == 0 || status == CC2_STATUS_STOP_COMPLETE;
}
static inline int cc2_report_after(struct timespec a, struct timespec b) {
    return a.tv_sec > b.tv_sec || (a.tv_sec == b.tv_sec && a.tv_nsec > b.tv_nsec);
}
static inline void cc2_note_stop_report(cc2_stop_report *report, double status, struct timespec received) {
    *report = (cc2_stop_report){.received = received, .status = (int)status};
}
static inline int mqtt_stopping(const mqtt_client *m) {
    return m->stop_report.status == CC2_STATUS_STOPPING;
}
static inline int mqtt_effective_sub_status(const mqtt_client *m) {
    if (mqtt_stopping(m) || m->sub_status == CC2_STATUS_STOPPING) return m->stop_report.status;
    return m->sub_status;
}
static inline int mqtt_effective_status(const mqtt_client *m) {
    return mqtt_stopping(m) ? CC2_STATUS_STOPPING : m->machine_status;
}
static inline int mqtt_recent(time_t received, time_t now) {
    return received > 0 && now >= received && now - received <= 15;
}
int mqtt_refresh_motion_snapshot(mqtt_client *m);
/* Consult independent standby checks immediately before the extra read. */
void mqtt_probe_standby(mqtt_client *c, int (*allow)(const mqtt_client *));
static inline int mqtt_motion_fresh(const mqtt_client *m) {
    time_t now=time(NULL);
    return m->connected && m->registered && m->snapshot_len && !m->input_len &&
           !m->large && !m->discard_remaining && mqtt_recent(m->motion_status_at,now) &&
           mqtt_recent(m->motion_snapshot_at,now);
}
static inline int mqtt_job_session_live(const mqtt_client *m,time_t now) {
    return m->connected&&m->registered&&m->snapshot_len&&mqtt_recent(m->job_telemetry_at,now);
}
static inline int mqtt_job_state_active(const mqtt_client *m,time_t now) {
    return m->job_state_active&&(mqtt_recent(m->job_state_at,now)||
        (m->job_state_current&&mqtt_job_session_live(m,now)));
}
#endif
