#define main cc2_main_original
#include "../src/main.c"
#undef main
#include <assert.h>

/* The firmware's own layout, as SAVE_CONFIG writes it. */
static const char HEADER[] =
    "\n\n#*# <---------------------- SAVE_CONFIG ---------------------->\n"
    "#*# DO NOT EDIT THIS BLOCK OR BELOW. The contents are auto-generated.\n"
    "#*#\n";
static const char AUTOSAVE[] =
    "\n\n#*# <---------------------- SAVE_CONFIG ---------------------->\n"
    "#*# DO NOT EDIT THIS BLOCK OR BELOW. The contents are auto-generated.\n"
    "#*#\n"
    "#*# [bed_mesh default]\n"
    "#*# version = 1\n"
    "#*# points = 0, 1\n";
static const char VENDOR[] =
    "[extruder]\n"
    "nozzle_diameter = 0.4\n"
    "[cover_switch_sensor]\n"
    "switch_pin = toolhead:PB0   # front cover magnet\n"
    "event_delay = 10.0\n"
    "[canvas_dev]\n"
    "serial = /dev/ttyS1\n"
    "nozzle_fan_off_pin = toolhead:PB0\n"
    "[stepper_x]\n"
    "switch_pin = toolhead:PB9\n";

static char response[4096];
static int status_of(const char *text) { int status = 0; sscanf(text, "HTTP/1.1 %d", &status); return status; }

static void write_file(const char *path, const char *text) {
    FILE *f = fopen(path, "wb"); assert(f);
    assert(fwrite(text, 1, strlen(text), f) == strlen(text)); fclose(f);
}

static char *read_all(const char *path) {
    size_t length = 0; char *text = plates_read_file(path, AUTOSAVE_FILE_MAX, &length);
    assert(text); return text;
}

#define GET 0
#define SAVE 1
#define RESTART 2
static int call(int handler, mqtt_client *mqtt, const char *body) {
    int pair[2]; assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    size_t length = body ? strlen(body) : 0;
    if (handler == GET) cover_sensor_response(pair[0]);
    else if (handler == SAVE) cover_sensor_save_response(pair[0], mqtt, body, length);
    else cover_sensor_restart_response(pair[0], mqtt, body, length);
    close(pair[0]);
    size_t used = 0; ssize_t n;
    while ((n = recv(pair[1], response + used, sizeof(response) - 1 - used, 0)) > 0) used += (size_t)n;
    response[used] = 0; close(pair[1]);
    return status_of(response);
}

static void fresh(mqtt_client *mqtt) {
    memset(mqtt, 0, sizeof(*mqtt));
    mqtt->connected = mqtt->registered = 1; mqtt->have_machine_status = 1; mqtt->machine_status = 1;
    mqtt->last_message = time(NULL);
    telemetry.fd = 0; telemetry.ready = 1; clock_gettime(CLOCK_MONOTONIC, &telemetry.last_rx);
}

static pid_t refuse_launch(void) { assert(!"the guard must stop this reboot"); return -1; }

static char *rewrite(const char *text, int disable) {
    cover_pin stock;
    assert(cover_config_pins(VENDOR, strlen(VENDOR), &stock));
    size_t length = 0;
    char *copy = cover_autosave_rewrite(text, strlen(text), disable, &stock, &length);
    if (copy) assert(strlen(copy) == length);
    return copy;
}

static const char DISABLED[] =
    "\n\n#*# <---------------------- SAVE_CONFIG ---------------------->\n"
    "#*# DO NOT EDIT THIS BLOCK OR BELOW. The contents are auto-generated.\n"
    "#*#\n"
    "#*# [bed_mesh default]\n"
    "#*# version = 1\n"
    "#*# points = 0, 1\n"
    "#*#\n"
    "#*#\n"
    "#*# [cover_switch_sensor]\n"
    "#*# switch_pin = !toolhead:PB0\n"
    "#*#\n"
    "#*#\n"
    "#*# [canvas_dev]\n"
    "#*# nozzle_fan_off_pin = !toolhead:PB0\n";

static void test_vendor(void) {
    cover_pin pin;
    assert(cover_pin_parse(" toolhead:PB0 ", 14, &pin) && !strcmp(pin.chip, "toolhead") &&
           !strcmp(pin.pin, "PB0") && !pin.invert && pin.pullup == 0);
    assert(cover_pin_parse("^!toolhead:PB0", 14, &pin) && pin.invert && pin.pullup == 1);
    assert(cover_pin_parse("~PB1", 4, &pin) && !strcmp(pin.chip, "mcu") && pin.pullup == -1);
    assert(!cover_pin_parse("toolhead:PB 1", strlen("toolhead:PB 1"), &pin));
    assert(!cover_pin_parse("", 0, &pin));
    cover_pin stock;
    assert(cover_config_pins(VENDOR, strlen(VENDOR), &stock) && !strcmp(stock.chip, "toolhead") &&
           !strcmp(stock.pin, "PB0") && !stock.invert);
    const char *bad[] = {
        "[cover_switch_sensor]\nswitch_pin = toolhead:PB0\n",
        "[cover_switch_sensor]\nswitch_pin = toolhead:PB0\n[canvas_dev]\nnozzle_fan_off_pin = toolhead:PB1\n",
        "[cover_switch_sensor]\nswitch_pin = toolhead:PB0\n[canvas_dev]\nnozzle_fan_off_pin = !toolhead:PB0\n",
        "[cover_switch_sensor]\nswitch_pin = toolhead:PB0\n[canvas_dev]\nserial = /dev/ttyS1\n",
        "[cover_switch_sensor]\nswitch_pin = bad pin\n[canvas_dev]\nnozzle_fan_off_pin = toolhead:PB0\n",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); ++i)
        assert(!cover_config_pins(bad[i], strlen(bad[i]), &stock));
    /* Case-insensitive section/key names and the last duplicate value wins, like the native INI reader. */
    const char *later = "[Cover_Switch_Sensor]\nSwitch_Pin = toolhead:PB2\n"
                        "[CANVAS_DEV]\nNOZZLE_FAN_OFF_PIN = toolhead:PB2\n";
    assert(cover_config_pins(later, strlen(later), &stock) && !strcmp(stock.pin, "PB2"));
    const char *win = "[cover_switch_sensor]\nswitch_pin = toolhead:PB2\nswitch_pin = toolhead:PB3\n"
                      "[canvas_dev]\nnozzle_fan_off_pin = toolhead:PB3\n";
    assert(cover_config_pins(win, strlen(win), &stock) && !strcmp(stock.pin, "PB3"));
}

static void test_rewrite(void) {
    char *added = rewrite(AUTOSAVE, 1);
    assert(added && !strcmp(added, DISABLED));
    /* Idempotent, and enabling restores the original bytes exactly. */
    char *again = rewrite(added, 1);
    assert(again && !strcmp(again, added));
    free(again);
    char *removed = rewrite(added, 0);
    assert(removed && !strcmp(removed, AUTOSAVE));
    free(removed);
    free(added);
    removed = rewrite(AUTOSAVE, 0);
    assert(removed && !strcmp(removed, AUTOSAVE));
    free(removed);

    /* Existing sections keep their other keys; a key already present is updated in place. */
    const char *shared =
        "\n\n#*# <---------------------- SAVE_CONFIG ---------------------->\n"
        "#*# DO NOT EDIT THIS BLOCK OR BELOW. The contents are auto-generated.\n#*#\n"
        "#*# [canvas_dev]\n#*# unload_fila_dist = 120\n"
        "#*# [stepper_z]\n#*# position_endstop = 5\n";
    added = rewrite(shared, 1);
    assert(added && strstr(added, "#*# [canvas_dev]\n#*# nozzle_fan_off_pin = !toolhead:PB0\n#*# unload_fila_dist = 120\n") &&
           strstr(added, "#*#\n#*#\n#*# [cover_switch_sensor]\n#*# switch_pin = !toolhead:PB0\n"));
    removed = rewrite(added, 0);
    /* The inserted cover section and its separators are removed; the added canvas key stays removed too. */
    assert(removed && !strstr(removed, "cover_switch_sensor") && !strstr(removed, "nozzle_fan_off_pin") &&
           strstr(removed, "#*# [canvas_dev]\n#*# unload_fila_dist = 120\n") &&
           strstr(removed, "#*# [stepper_z]\n#*# position_endstop = 5\n"));
    free(added); free(removed);
    /* A file that ends without a newline keeps doing so. */
    char no_tail[1024]; snprintf(no_tail, sizeof(no_tail), "%s", HEADER);
    strncat(no_tail, "#*# [canvas_dev]\n#*# unload_fila_dist = 120", sizeof(no_tail) - strlen(no_tail) - 1);
    added = rewrite(no_tail, 1);
    assert(added && strstr(added, "#*# [canvas_dev]\n#*# nozzle_fan_off_pin = !toolhead:PB0\n#*# unload_fila_dist = 120\n#*#\n#*#\n"
                                  "#*# [cover_switch_sensor]\n#*# switch_pin = !toolhead:PB0"));
    free(added);

    /* Half states, wrong pins, wrong polarity and foreign layouts are refused. */
    const char *foreign[] = {
        "\n\n#*# <---------------------- SAVE_CONFIG ---------------------->\n"
        "#*# DO NOT EDIT THIS BLOCK OR BELOW. The contents are auto-generated.\n#*#\n"
        "#*# [cover_switch_sensor]\n#*# switch_pin = !toolhead:PB0\n",
        "\n\n#*# <---------------------- SAVE_CONFIG ---------------------->\n"
        "#*# DO NOT EDIT THIS BLOCK OR BELOW. The contents are auto-generated.\n#*#\n"
        "#*# [cover_switch_sensor]\n#*# switch_pin = !toolhead:PB1\n"
        "#*# [canvas_dev]\n#*# nozzle_fan_off_pin = !toolhead:PB1\n",
        "\n\n#*# <---------------------- SAVE_CONFIG ---------------------->\n"
        "#*# DO NOT EDIT THIS BLOCK OR BELOW. The contents are auto-generated.\n#*#\n"
        "#*# [cover_switch_sensor]\n#*# switch_pin = toolhead:PB0\n"
        "#*# [canvas_dev]\n#*# nozzle_fan_off_pin = toolhead:PB0\n",
        "\n\n#*# <---------------------- SAVE_CONFIG ---------------------->\n"
        "#*# DO NOT EDIT THIS BLOCK OR BELOW. The contents are auto-generated.\n#*#\n"
        "#*# [cover_switch_sensor]\n#*# switch_pin = !toolhead:PB0\n#*# switch_pin = !toolhead:PB0\n",
        "\n\n#*# <---------------------- SAVE_CONFIG ---------------------->\n"
        "#*# DO NOT EDIT THIS BLOCK OR BELOW. The contents are auto-generated.\n#*#\n"
        "#*# [Cover_Switch_Sensor]\n#*# switch_pin = !toolhead:PB0\n",
        "\n\n#*# <---------------------- SAVE_CONFIG ---------------------->\n"
        "#*# DO NOT EDIT THIS BLOCK OR BELOW. The contents are auto-generated.\n#*#\n"
        "#*# [cover_switch_sensor]\n\n#*# [canvas_dev]\n#*# nozzle_fan_off_pin = !toolhead:PB0\n",
    };
    for (size_t i = 0; i < sizeof(foreign) / sizeof(*foreign); ++i) assert(!rewrite(foreign[i], 1) && !rewrite(foreign[i], 0));
    assert(!rewrite("[printer]\nkinematics = corexy\n", 1));
    assert(!rewrite("#*# <---------------------- SAVE_CONFIG ---------------------->\n#*# [canvas_dev]\n", 1));
}

static void test_http(void) {
    mqtt_client mqtt; fresh(&mqtt);
    printer_autosave_path = "autosave.cfg"; printer_config_path = "printer_dsp.cfg";
    cover_sensor_pending_path = "cover-pending"; boot_id_path = "boot_id";
    canvas_unload_pending_path = "pull-pending"; rotation_pending_path = "rotation-pending";
    write_file("autosave.cfg", AUTOSAVE); write_file("printer_dsp.cfg", VENDOR); write_file("boot_id", "boot-one\n");
    unlink("autosave_backup.cfg"); unlink("cover-pending"); unlink("pull-pending"); unlink("rotation-pending");

    assert(call(GET, &mqtt, NULL) == 200 && strstr(response, "\"supported\":true") &&
           strstr(response, "\"editable\":true") && strstr(response, "\"disabled\":false") &&
           strstr(response, "\"custom\":false") && strstr(response, "\"pending_restart\":false") &&
           strstr(response, "\"pending_value\":null") && strstr(response, "\"restart\":\"none\""));

    const char *refused[] = {"", "on", "off", "Disable", "disable later", "enable x"};
    for (size_t i = 0; i < sizeof(refused) / sizeof(*refused); ++i) {
        assert(call(SAVE, &mqtt, refused[i]) == 400);
    }
    char *unchanged = read_all("autosave.cfg"); assert(!strcmp(unchanged, AUTOSAVE)); free(unchanged);

    mqtt.machine_status = 2; assert(call(SAVE, &mqtt, "disable") == 409 && strstr(response, "idle"));
    fresh(&mqtt); mqtt.last_message = time(NULL) - 60; assert(call(SAVE, &mqtt, "disable") == 409);
    fresh(&mqtt); assert(call(SAVE, &mqtt, "disable") == 200 && strstr(response, "\"disabled\":true") &&
           strstr(response, "\"pending_restart\":true") && strstr(response, "\"pending_value\":true"));
    char *saved = read_all("autosave.cfg"), *backup = read_all("autosave_backup.cfg");
    assert(!strcmp(saved, DISABLED) && !strcmp(backup, AUTOSAVE));
    free(saved); free(backup);
    char *marker = read_all("cover-pending"); assert(!strcmp(marker, "boot-one\n1")); free(marker);
    /* Other CC2-side SAVE_CONFIG paths are refused while the override waits for its restart. */
    assert(other_autosave_guard() && strstr(other_autosave_guard(), "cover sensor change"));
    /* Re-saving the same value is a no-op success. */
    assert(call(SAVE, &mqtt, "disable") == 200 && strstr(response, "\"pending_restart\":true"));

    assert(call(RESTART, &mqtt, "restart") == 400 && !reboot_pending);
    mqtt.machine_status = 2; assert(call(RESTART, &mqtt, "RESTART") == 409 && !reboot_pending);
    fresh(&mqtt);
    assert(call(RESTART, &mqtt, "RESTART\n") == 202 && reboot_pending && reboot_guard == plates_reboot_guard);
    assert(call(GET, &mqtt, NULL) == 200 && strstr(response, "\"restart\":\"restarting\""));
    assert(call(SAVE, &mqtt, "enable") == 409 && strstr(response, "restart is already pending"));
    reboot_launcher = refuse_launch; mqtt.machine_status = 2; reboot_due = recovery_clock() - 1;
    recovery_tick();
    assert(!reboot_pending && !strcmp(reboot_error, "printer_busy"));
    assert(call(GET, &mqtt, NULL) == 200 && strstr(response, "\"restart\":\"printer_busy\"") &&
           strstr(response, "\"pending_restart\":true"));
    assert(call(GET, &mqtt, NULL) == 200 && strstr(response, "\"restart\":\"none\""));
    reboot_guard = NULL; reboot_error = "none"; fresh(&mqtt);

    /* A native SAVE_CONFIG that regenerated autosave.cfg from its boot memory dropped the staged
     * override: reported as a conflict, the restart is refused, and saving again repairs it. */
    write_file("autosave.cfg", AUTOSAVE);
    assert(call(GET, &mqtt, NULL) == 200 && strstr(response, "\"pending_conflict\":true") &&
           strstr(response, "\"pending_restart\":false") && strstr(response, "\"disabled\":false"));
    assert(call(RESTART, &mqtt, "RESTART") == 409 && strstr(response, "changed after staging"));
    assert(call(SAVE, &mqtt, "disable") == 200 && strstr(response, "\"pending_conflict\":false") &&
           strstr(response, "\"pending_restart\":true"));
    saved = read_all("autosave.cfg"); assert(!strcmp(saved, DISABLED)); free(saved);

    /* After the next boot the staged override is the one in effect and the marker is gone. */
    write_file("boot_id", "boot-two\n");
    assert(call(GET, &mqtt, NULL) == 200 && strstr(response, "\"pending_restart\":false") &&
           strstr(response, "\"disabled\":true") && access("cover-pending", F_OK) != 0);

    /* Enabling removes the pair, keeps unrelated keys and restores the stock bytes when unchanged. */
    assert(call(SAVE, &mqtt, "enable") == 200 && strstr(response, "\"disabled\":false") &&
           strstr(response, "\"pending_restart\":true") && strstr(response, "\"pending_value\":false"));
    char *restored = read_all("autosave.cfg"); assert(!strcmp(restored, AUTOSAVE)); free(restored);
    marker = read_all("cover-pending"); assert(!strcmp(marker, "boot-two\n0")); free(marker);
    write_file("boot_id", "boot-three\n");
    assert(call(GET, &mqtt, NULL) == 200 && strstr(response, "\"pending_restart\":false") &&
           strstr(response, "\"disabled\":false") && access("cover-pending", F_OK) != 0);

    /* Failure to persist restart tracking must never change autosave.cfg. */
    cover_sensor_pending_path = "missing-directory/pending";
    assert(call(SAVE, &mqtt, "disable") == 500 && strstr(response, "configuration unchanged"));
    restored = read_all("autosave.cfg"); assert(!strcmp(restored, AUTOSAVE)); free(restored);
    cover_sensor_pending_path = "cover-pending";
    boot_id_path = "missing-boot-id";
    assert(call(SAVE, &mqtt, "disable") == 500 && strstr(response, "configuration unchanged"));
    restored = read_all("autosave.cfg"); assert(!strcmp(restored, AUTOSAVE)); free(restored);
    boot_id_path = "boot_id";

    /* A failed autosave commit rolls the marker back. */
    unlink("cover-pending"); mkdir("autosave.cfg.cc2-new", 0700);
    assert(call(SAVE, &mqtt, "disable") == 500 && access("cover-pending", F_OK) != 0);
    rmdir("autosave.cfg.cc2-new");
    restored = read_all("autosave.cfg"); assert(!strcmp(restored, AUTOSAVE)); free(restored);

    /* A foreign override in autosave, or an unsupported base layout, is reported and left alone. */
    const char *foreign_saved = HEADER;
    (void)foreign_saved;
    write_file("autosave.cfg",
        "\n\n#*# <---------------------- SAVE_CONFIG ---------------------->\n"
        "#*# DO NOT EDIT THIS BLOCK OR BELOW. The contents are auto-generated.\n#*#\n"
        "#*# [canvas_dev]\n#*# nozzle_fan_off_pin = !toolhead:PB7\n");
    assert(call(GET, &mqtt, NULL) == 200 && strstr(response, "\"custom\":true") &&
           strstr(response, "\"editable\":false") && strstr(response, "\"disabled\":false"));
    assert(call(SAVE, &mqtt, "disable") == 409 && strstr(response, "already overrides"));
    unchanged = read_all("autosave.cfg"); assert(strstr(unchanged, "!toolhead:PB7")); free(unchanged);
    write_file("autosave.cfg", AUTOSAVE);
    write_file("printer_dsp.cfg", "[cover_switch_sensor]\nswitch_pin = toolhead:PB0\n");
    assert(call(GET, &mqtt, NULL) == 200 && strstr(response, "\"supported\":false") &&
           strstr(response, "\"editable\":false"));
    assert(call(SAVE, &mqtt, "disable") == 409 && strstr(response, "no supported front cover sensor"));
    unchanged = read_all("autosave.cfg"); assert(!strcmp(unchanged, AUTOSAVE)); free(unchanged);
}

int main(void) {
    char dir[] = "cc2-cover-sensor-XXXXXX";
    assert(mkdtemp(dir) && chdir(dir) == 0);
    test_vendor();
    test_rewrite();
    test_http();
    puts("PASS cover sensor: pin parsing, strict SAVE_CONFIG rewrite, pending restart, conflict and guards");
    return 0;
}
