/* Optional exact HTTP hostnames. Owned by the HTTP event loop. There is no
 * DNS lookup, DHCP-derived trust, or file access during a request check. */
#ifndef CC2_TRUSTED_HOSTS_H
#define CC2_TRUSTED_HOSTS_H
#include "connections/json.h"
#include <fcntl.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef CC2_HOSTS_DIR
#define CC2_HOSTS_DIR "/opt/usr/cc2-trusted-hosts"
#endif
#define CC2_HOSTS_FILE "hosts.json"
enum { TRUSTED_MAX = 8, TRUSTED_LENGTH = 249, TRUSTED_DOC = 2048 };
struct trusted_list {
    int count;
    char name[TRUSTED_MAX][TRUSTED_LENGTH + 1]; /* Host[256] also needs :65535 and NUL. */
};
static struct trusted_list trusted_hosts;
static int trusted_storage_error;

static inline int trusted_authority(const char *host, int port) {
    if (!trusted_hosts.count) return 0;
    const char *colon = strchr(host, ':');
    char suffix[16];
    snprintf(suffix, sizeof suffix, ":%d", port);
    if (!colon || strcmp(colon, suffix)) return 0;
    size_t n = (size_t)(colon - host);
    for (int i = 0; i < trusted_hosts.count; ++i) {
        const char *name = trusted_hosts.name[i];
        if (n == strlen(name) && !strncasecmp(name, host, n)) return 1;
    }
    return 0;
}

/* ASCII DNS labels only. The final label cannot denote a number in the
 * browser's IPv4 parser (including compact, octal and hexadecimal forms). */
static inline int trusted_name(char *dest, const char *src) {
    size_t len = strlen(src), start = 0;
    if (!len || len > TRUSTED_LENGTH) return 0;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)src[i];
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (c == '.') {
            if (i == start || dest[i-1] == '-') return 0;
            start = i + 1;
        } else if (i - start >= 63 || !((c >= 'a' && c <= 'z') ||
                   (c >= '0' && c <= '9') || (c == '-' && i != start))) return 0;
        dest[i] = (char)c;
    }
    dest[len] = '\0';
    const char *tail = dest + start;
    if (!*tail || dest[len-1] == '-' || !strcmp(tail, "localhost")) return 0;
    if (!tail[strspn(tail, "0123456789")]) return 0;
    return strncmp(tail, "0x", 2) || tail[2 + strspn(tail + 2, "0123456789abcdef")] != 0;
}

static inline int trusted_array(const ng_json *j, const char *key, struct trusted_list *out) {
    int a = ng_member(j, 0, key);
    if (a < 0 || j->v[a].type != '[' || j->v[a].count > TRUSTED_MAX) return 0;
    out->count = j->v[a].count;
    for (int i = 0; i < out->count; ++i) {
        const ng_token *item = &j->v[a + 1 + i];
        if (item->type != '"' || !trusted_name(out->name[i], item->text)) return 0;
        for (int k = 0; k < i; ++k)
            if (!strcmp(out->name[k], out->name[i])) return 0;
    }
    return 1;
}

/* A stale tab must not silently re-authorize a name that another tab removed.
 * 1 = valid, 0 = malformed, -1 = stale. Stored documents omit previous. */
static inline int trusted_parse(const char *text, size_t n, int edit, struct trusted_list *next) {
    ng_json j;
    struct trusted_list previous;
    if (n > (size_t)TRUSTED_DOC * (edit ? 2 : 1) || !ng_json_parse(&j, text, n) ||
        j.v[0].count != (edit ? 2 : 1) || !trusted_array(&j, "hosts", next)) return 0;
    if (!edit) return 1;
    if (!trusted_array(&j, "previous", &previous)) return 0;
    if (previous.count != trusted_hosts.count) return -1;
    for (int i = 0; i < previous.count; ++i)
        if (strcmp(previous.name[i], trusted_hosts.name[i])) return -1;
    return 1;
}

static inline size_t trusted_json(char text[TRUSTED_DOC], const struct trusted_list *list) {
    /* Only validated ASCII labels. At most 13 + 8 * (249 + 3) bytes. */
    size_t n = (size_t)snprintf(text, TRUSTED_DOC, "{\"hosts\":[");
    for (int i = 0; i < list->count; ++i)
        n += (size_t)snprintf(text + n, TRUSTED_DOC - n, "%s\"%s\"", i ? "," : "", list->name[i]);
    return n + (size_t)snprintf(text + n, TRUSTED_DOC - n, "]}\n");
}

static inline int trusted_directory(int create) {
    if (create && mkdir(CC2_HOSTS_DIR, 0700) && errno != EEXIST) return -1;
    int dir = open(CC2_HOSTS_DIR, O_DIRECTORY | O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (dir < 0) return -1;
    struct stat s;
    if (!fstat(dir, &s) && s.st_uid == geteuid() && (s.st_mode & 07777) == 0700) return dir;
    close(dir);
    errno = EACCES;
    return -1;
}

static inline void trusted_load(void) {
    trusted_hosts = (struct trusted_list){0};
    int dir = trusted_directory(0);
    if (dir < 0) { trusted_storage_error = errno != ENOENT; return; }
    int fd = openat(dir, CC2_HOSTS_FILE, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    trusted_storage_error = fd < 0 && errno != ENOENT;
    close(dir);
    if (fd < 0) return;
    struct stat s;
    char text[TRUSTED_DOC];
    struct trusted_list next = {0};
    int ok = !fstat(fd, &s) && S_ISREG(s.st_mode) && s.st_nlink == 1 &&
             s.st_uid == geteuid() && (s.st_mode & 07777) == 0600 &&
             s.st_size > 0 && s.st_size < TRUSTED_DOC &&
             read(fd, text, sizeof text) == s.st_size &&
             trusted_parse(text, (size_t)s.st_size, 0, &next) == 1;
    close(fd);
    if (ok) trusted_hosts = next;
    trusted_storage_error = !ok;
}

static inline int trusted_save(const struct trusted_list *next) {
    if (trusted_storage_error) return 0;
    int dir = trusted_directory(1);
    if (dir < 0) return 0;
    char tmp[48], text[TRUSTED_DOC];
    size_t n = trusted_json(text, next);
    snprintf(tmp, sizeof tmp, ".hosts.%ld", (long)getpid());
    int fd = openat(dir, tmp, O_WRONLY | O_CLOEXEC | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (fd < 0) { close(dir); return 0; }
    int ok = write(fd, text, n) == (ssize_t)n && !fsync(fd);
    if (close(fd)) ok = 0;
    if (ok) ok = !renameat(dir, tmp, dir, CC2_HOSTS_FILE);
    if (!ok) unlinkat(dir, tmp, 0);
    else {
        trusted_hosts = *next;
        ok = !fsync(dir);
    }
    close(dir);
    return ok;
}
#endif
