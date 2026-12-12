#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../src/connections/json_large.h"
#define CC2_COMMUNITY_FIRMWARE_VERSION "fixture"
static char response[20000];
static void respond(int fd, int code, const char *reason, const char *type, const char *body, size_t length) {
    (void)fd; (void)reason; (void)type;
    assert(code == 200 && length < sizeof(response));
    memcpy(response, body, length); response[length] = 0;
}
#include "../src/firmware_versions.h"
static void put(const char *text, size_t size) {
    FILE *f = fopen(firmware_versions_path, "wb"); assert(f);
    assert(fwrite(text, 1, size, f) == size); assert(!fclose(f));
}
static void absent(void) {
    size_t length = 99;
    assert(!firmware_versions_read(&length) && length == 0);
    firmware_versions_response(-1);
    assert(!strcmp(response, "{\"community_firmware\":\"fixture\",\"printer\":null}\n"));
}
int main(void) {
    char folder[] = "/tmp/cc2-versions-XXXXXX"; assert(mkdtemp(folder));
    char file[256]; assert(snprintf(file, sizeof(file), "%s/versions", folder) > 0);
    firmware_versions_path = file;
    absent();
    const char *valid = "{\"machine\":{\"model\":\"Centauri Carbon 2\"},\"versions\":[{\"ota_version\":\"02.02.00.03\"}]}";
    put(valid, strlen(valid));
    size_t length = 0; char *text = firmware_versions_read(&length);
    assert(text && length == strlen(valid) && !strcmp(text, valid)); free(text);
    firmware_versions_response(-1); assert(strstr(response, valid));
    put("[1,2]", 5); absent();
    put("{broken", 7); absent();
    char *large = malloc(FIRMWARE_VERSIONS_MAX + 1); assert(large);
    memset(large, ' ', FIRMWARE_VERSIONS_MAX + 1); memcpy(large, "{}", 2);
    put(large, FIRMWARE_VERSIONS_MAX);
    text = firmware_versions_read(&length); assert(text && length == FIRMWARE_VERSIONS_MAX); free(text);
    put(large, FIRMWARE_VERSIONS_MAX + 1); absent(); free(large);
    assert(!unlink(file)); assert(!symlink("/dev/null", file)); absent(); assert(!unlink(file));
    assert(!mkfifo(file, 0600)); alarm(3); absent(); alarm(0); assert(!unlink(file));
    assert(!mkdir(file, 0700)); absent(); assert(!rmdir(file)); assert(!rmdir(folder));
    puts("PASS: firmware metadata regular file, bounds, JSON, symlink, FIFO and directory");
    return 0;
}
