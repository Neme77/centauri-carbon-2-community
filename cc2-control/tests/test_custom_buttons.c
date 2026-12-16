#define main cc2_original_main
#include "../src/main.c"
#undef main
#include <assert.h>

static void request(const char *body, const char *expected, int preferences) {
    int pair[2];
    char response[1024];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    if (preferences) preferences_put_response(pair[0], body, strlen(body));
    else custom_buttons_response(pair[0], body != NULL, body, body ? strlen(body) : 0);
    close(pair[0]);
    ssize_t len = read(pair[1], response, sizeof(response) - 1);
    assert(len > 0);
    response[len] = 0;
    close(pair[1]);
    if (!strstr(response, expected)) fprintf(stderr, "%s\n", response);
    assert(strstr(response, expected));
}

static void write_list(const char *expected, const char *next, const char *status) {
    char body[1024];
    snprintf(body, sizeof(body), "{\"revision\":%u,\"custom_buttons\":%s}",
             (unsigned)cc2_crc32_update(0, expected, strlen(expected)), next);
    request(body, status, 0);
}

int main(void) {
    char temporary[] = "/tmp/cc2-custom-XXXXXX", prefs[512];
    assert(mkdtemp(temporary));
    snprintf(prefs, sizeof(prefs), "%s/ui-preferences.json", temporary);
    ui_preferences_path = prefs;

    const char *saved = "[{\"label\":\"Probe \\\"status\\\"\",\"gcode\":\"M105\\nM114 ; Status\"}]";
    request(NULL, "\"buttons\":[]", 0);
    write_list("[]", saved, "200 OK");
    write_list("[]", "[]", "409 Conflict");
    write_list(saved, "[{\"label\":\" \",\"gcode\":\"M105\"}]", "400 Bad Request");
    write_list(saved, "[{\"label\":\"A\",\"gcode\":\"\\u0000M105\"}]", "400 Bad Request");
    request(NULL, saved, 0);
    request("{\"theme\":\"ember\"}", "200 OK", 1);
    assert(!strcmp(preferences_theme(), "ember"));
    request(NULL, saved, 0);
    struct stat stat;
    assert(!lstat(prefs, &stat) && (stat.st_mode & 0777) == 0600);
    write_list(saved, "[]", "200 OK");
    request(NULL, "\"buttons\":[]", 0);
    assert(!strcmp(preferences_theme(), "ember"));
    assert(!unlink(prefs) && !rmdir(temporary));

    puts("PASS: custom console button persistence, validation and stale-write protection");
}
