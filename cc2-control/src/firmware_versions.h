/* GET /api/firmware/versions: the firmware the printer runs, as its own display shows it.
 * The touchscreen reads /opt/inst/firmware_version/versions.json (data_get_firmware_version in ec-eeb001-gui); this
 * serves the same file unchanged, so Settings > About shows the same versions as the display. The file is only read:
 * at most FIRMWARE_VERSIONS_MAX bytes, and only a JSON object is passed on (anything else, a missing file or a larger
 * one is reported as null, never as an error page). "community_firmware" is the CC2 Community firmware family this
 * CC2 Control was built for, as in GET /api/v1/system/info.
 * Reply: 200 {"community_firmware":"<build family>","printer":{…versions.json…}|null} */
#ifndef CC2_FIRMWARE_VERSIONS_H
#define CC2_FIRMWARE_VERSIONS_H
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#define FIRMWARE_VERSIONS_MAX 16384
static const char *firmware_versions_path = "/opt/inst/firmware_version/versions.json";

/* The file text when it is a JSON object within the limit, else NULL. The caller frees it. */
static char *firmware_versions_read(size_t *length) {
    *length = 0;
    /* A FIFO must never stall the HTTP server; never follow a replaced leaf symlink. */
    int file = open(firmware_versions_path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (file < 0) return NULL;
    struct stat st;
    if (fstat(file, &st) || !S_ISREG(st.st_mode) || st.st_size < 0 || st.st_size > FIRMWARE_VERSIONS_MAX) {
        close(file);
        return NULL;
    }
    char *text = malloc(FIRMWARE_VERSIONS_MAX + 1);
    if (!text) { close(file); return NULL; }
    size_t used = 0;
    int failed = 0;
    while (used <= FIRMWARE_VERSIONS_MAX) {
        ssize_t got = read(file, text + used, FIRMWARE_VERSIONS_MAX + 1 - used);
        if (got < 0 && errno == EINTR) continue;
        if (got < 0) { failed = 1; break; }
        if (!got) break;
        used += (size_t)got;
    }
    close(file);
    if (failed || used > FIRMWARE_VERSIONS_MAX) { free(text); return NULL; }
    text[used] = 0;
    ngl_json *doc = malloc(sizeof(*doc)); /* ~230 KiB: never on the stack */
    int ok = doc && ngl_json_parse(doc, text, used) && doc->v[0].type == '{';
    free(doc);
    if (!ok) { free(text); return NULL; }
    *length = used;
    return text;
}

static void firmware_versions_response(int fd) {
    size_t length = 0;
    char *printer = firmware_versions_read(&length);
    const char *head = "{\"community_firmware\":\"" CC2_COMMUNITY_FIRMWARE_VERSION "\",\"printer\":";
    size_t size = strlen(head) + (printer ? length : 4) + 3;
    char *body = malloc(size);
    if (!body) {
        free(printer);
        respond(fd, 500, "Internal Server Error", "application/json; charset=utf-8", "{\"error\":\"memory\"}\n", 19);
        return;
    }
    int used = snprintf(body, size, "%s%s}\n", head, printer ? printer : "null");
    respond(fd, 200, "OK", "application/json; charset=utf-8", body, used > 0 ? (size_t)used : 0);
    free(body);
    free(printer);
}
#endif
