/* Only local fixture files and socketpair. The native save below is a model of
 * replacing the block from RAM, not an invocation of printer firmware. */
#define main cc2_main_original
#include "../src/main.c"
#undef main
#include <assert.h>

#define HEADER "\n\n" AUTOSAVE_MARKER "\n#*# DO NOT EDIT THIS BLOCK OR BELOW. The contents are auto-generated.\n#*#\n"
#define OTHER "#*# [stepper_z]\n#*# position_endstop = 5.539131\n"
#define CANVAS "#*# [canvas_dev]\n"
#define UNLOAD "#*# unload_fila_dist = 86\n#*# J = 255\n"
#define CONFIG "[other]\nK=1\n[canvas_dev]\nK=70  # length\nI=15 # fan\nJ=255\n"
static mqtt_client client;
static char reply[2048];

static void put_cfg(const char *file, const char *text) {
    FILE *f = fopen(file, "wb");
    assert(f && fwrite(text, 1, strlen(text), f) == strlen(text));
    assert(!fclose(f));
}

static void same_cfg(const char *path, const char *expected) {
    size_t n;
    char *text = plates_read_file(path, AUTOSAVE_FILE_MAX, &n);
    assert(text && n == strlen(expected) && !strcmp(text, expected));
    free(text);
}

static int api(const char *command) {
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    if (command) purge_save_response(pair[0], &client, command, strlen(command));
    else purge_response(pair[0]);
    close(pair[0]);
    size_t pos = 0;
    ssize_t got;
    while ((got = read(pair[1], reply + pos, sizeof(reply) - pos - 1)) > 0) pos += (size_t)got;
    reply[pos] = 0;
    close(pair[1]);
    int status;
    assert(sscanf(reply, "HTTP/1.1 %d", &status) == 1);
    return status;
}

static int change(const char *action) {
    purge_state s;
    assert(purge_load(&s));
    char body[128];
    snprintf(body, sizeof(body), "%s:%s", s.revision, action);
    free(s.file);
    return api(body);
}

static void boot(const char *id) {
    put_cfg(boot_id_path, id);
    client.connected = client.registered = client.have_machine_status = client.machine_status = 1;
    client.last_message = time(NULL);
    telemetry.fd = 0;
    telemetry.ready = 1;
    clock_gettime(CLOCK_MONOTONIC, &telemetry.last_rx);
}

static void save_from_memory(int i, int k) {
    FILE *f = fopen(printer_autosave_path, "wb");
    assert(f);
    fputs(HEADER OTHER "#*#\n#*#\n" CANVAS UNLOAD, f);
    if (k >= 0) fprintf(f, "#*# K = %d\n", k);
    if (i >= 0) fprintf(f, "#*# I = %d\n", i);
    fputs("#*#\n#*# [input_shaper]\n#*# shaper_type_x = zv\n", f);
    assert(!fclose(f));
}

int main(int argc, char **argv) {
    printer_autosave_path = "autosave.cfg";
    printer_config_path = argc > 1 ? argv[1] : "printer_dsp.cfg";
    boot_id_path = "boot_id";
    canvas_unload_pending_path = "pull-pending";
    purge_receipt_path = "purge-pending";
    if (argc == 1) put_cfg(printer_config_path, CONFIG);
    boot("one");
    put_cfg(printer_autosave_path, HEADER OTHER);
    assert(api(NULL) == 200 && strstr(reply, "\"base\":[15,70]") && strstr(reply, "\"saved\":[-1,-1]"));
    assert(change("default:keep") == 200 && access(purge_receipt_path, F_OK) && access("autosave_backup.cfg", F_OK));
    same_cfg(printer_autosave_path, HEADER OTHER);
    puts("PASS firmware defaults, read and no-op without writes");
    put_cfg(printer_autosave_path, HEADER OTHER "\n");
    purge_state initial;
    assert(purge_load(&initial));
    size_t written;
    char *added = purge_edit(&initial, (int[2]){0, 123}, &written);
    assert(added && written == strlen(added));
    assert(!strcmp(added, HEADER OTHER "#*#\n#*#\n" CANVAS "#*# I = 0\n#*# K = 123\n\n"));
    free(added);
    free(initial.file);
    put_cfg(printer_autosave_path, HEADER OTHER);
    puts("PASS first override keeps bare trailing newlines outside the block");
    const char *bad[] = {"256:70","-1:70","15:9","15:301","1.5:70","01:70","1:",":11","1:10:0","1:11\n","keep:reset"};
    for (size_t j = 0; j < sizeof(bad) / sizeof(*bad); j++) assert(change(bad[j]) == 400);
    assert(api("1:10") == 400);
    char request[96];
    memset(request, 'b', 64);
    strcpy(request + 64, ":255:300");
    assert(api(request) == 409);
    int pair[2];
    assert(!purge_request(request, strlen(request) + 1, pair));
    assert(purge_request(request, strlen(request), pair) && pair[0] == 255 && pair[1] == 300);
    puts("PASS strict input, ranges and stale revision");
    client.machine_status = 2; assert(change("0:10") == 409);
    client.machine_status = 1; client.last_message -= 30; assert(change("0:10") == 409);
    boot("one");
    plates_cal.stage = CAL_SAVING; assert(change("0:10") == 409); plates_cal.stage = 0;
    put_cfg(canvas_unload_pending_path, "one");
    assert(change("0:10") == 409);
    assert(!unlink(canvas_unload_pending_path));
    same_cfg(printer_autosave_path, HEADER OTHER);
    puts("PASS busy, stale telemetry and competing saves");
    assert(change("0:keep") == 200 && purge_pending() && pending_autosave_guard());
    assert(strstr(reply, "\"saved\":[0,-1]") && strstr(reply, "\"pending\":true"));
    same_cfg("autosave_backup.cfg", HEADER OTHER);
    assert(!reboot_pending);
    puts("PASS zero I is an override, K omitted and no automatic restart");
    save_from_memory(-1, -1);
    assert(api(NULL) == 200 && strstr(reply, "\"conflict\":true") && strstr(reply, "\"expected\":[0,-1]"));
    assert(change("keep:10") == 409);
    assert(change("0:10") == 200 && strstr(reply, "\"conflict\":false"));
    puts("PASS model SAVE_CONFIG before reboot, detect lost override and require explicit choice");
    boot("two");
    purge_state loaded;
    assert(purge_load(&loaded) && !loaded.pending && !loaded.conflict && !loaded.foreign);
    assert(loaded.saved.value[0] == 0 && loaded.saved.value[1] == 10);
    assert(strstr(loaded.file, UNLOAD) && strstr(loaded.file, OTHER));
    save_from_memory(loaded.saved.value[0], loaded.saved.value[1]);
    free(loaded.file);
    assert(api(NULL) == 200 && strstr(reply, "\"pending\":false") && strstr(reply, "\"conflict\":false"));
    assert(strstr(reply, "\"saved\":[0,10]"));
    assert(!purge_pending());
    puts("PASS model SAVE_CONFIG after restart and reordered keys");
    assert(change("default:keep") == 200 && strstr(reply, "\"saved\":[-1,10]"));
    boot("three");
    save_from_memory(-1, 10);
    assert(change("keep:default") == 200 && strstr(reply, "\"saved\":[-1,-1]"));
    boot("four");
    assert(purge_load(&loaded) && !loaded.conflict && strstr(loaded.file, UNLOAD));
    assert(strstr(loaded.file, OTHER) && strstr(loaded.file, "shaper_type_x"));
    free(loaded.file);
    puts("PASS selective reset, J, pull-back and calibration preservation");
    save_from_memory(100, 84);
    assert(api(NULL) == 200 && strstr(reply, "\"editable\":false") && strstr(reply, "\"conflict\":true"));
    assert(change("default:default") == 409);
    assert(!unlink(purge_receipt_path));
    assert(change("0:keep") == 409);
    puts("PASS foreign overrides with and without a receipt");
    const char *layouts[] = {"", &HEADER[2], "\n" AUTOSAVE_MARKER "\n#*#\n",
        HEADER OTHER "\n" CANVAS, HEADER CANVAS CANVAS, HEADER "#*# [Canvas_dev]\n", HEADER CANVAS "#*# k=16\n",
        HEADER CANVAS "#*# I=2\n#*# I=3\n", HEADER CANVAS "#*# I=-1\n", HEADER HEADER,
        HEADER CANVAS "#*# K=301\n", HEADER CANVAS "#*# K=50.1\n", HEADER "#*#[canvas_dev]\n"};
    for (size_t i = 0; i < sizeof(layouts) / sizeof(*layouts); i++) {
        put_cfg(printer_autosave_path, layouts[i]);
        assert(api(NULL) == 200 && strstr(reply, "\"reason\":\"layout\""));
        same_cfg(printer_autosave_path, layouts[i]);
    }
    puts("PASS malformed layouts rejected without edits");
    put_cfg(printer_autosave_path, HEADER OTHER);
    assert(purge_load(&loaded));
    put_cfg(printer_autosave_path, HEADER CANVAS UNLOAD);
    int two[2] = {255, 300};
    assert(purge_commit(&loaded, two) == 409);
    free(loaded.file);
    assert(!mkdir("autosave_backup.cfg.cc2-new", 0700));
    assert(change("255:300") == 500 && access(purge_receipt_path, F_OK));
    assert(!rmdir("autosave_backup.cfg.cc2-new"));
    same_cfg(printer_autosave_path, HEADER CANVAS UNLOAD);
    assert(change("255:300") == 200);
    boot("five");
    save_from_memory(255, -1);
    assert(api(NULL) == 200 && strstr(reply, "\"conflict\":true") && strstr(reply, "\"pending\":false"));
    assert(change("keep:default") == 200);
    if (argc == 1) same_cfg(printer_config_path, CONFIG);
    puts("PASS concurrent edit, backup failure, post-boot loss and explicit reset");
    return 0;
}
