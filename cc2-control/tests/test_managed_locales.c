/* Offline dispatcher lab. Inherit one connected UNIX socket for the HTTP
 * response. Use a synthetic post-handshake endpoint and ephemeral cookie. */
#if !CC2_ACCESS_TEST || !CC2_MANAGED_GZIP_LOCALES || !CC2_PANEL_ACCESS
#error Only for managed locale lab
#endif
#define main unused_control_main
#include "../src/main.c"
#undef main
#include <assert.h>

int main(int argc, char **argv) {
    assert(argc == 7);
    alarm(20);
    const int fd = atoi(argv[1]);
    struct sockaddr_storage remote;
    socklen_t len = sizeof(remote);
    assert(fd >= 3 && !getpeername(fd, (struct sockaddr *)&remote, &len) && remote.ss_family == AF_UNIX);
    assert(!strcmp(argv[2], "GET") || !strcmp(argv[2], "HEAD"));
    assert(!strcmp(argv[3], "/") || !strncmp(argv[3], "/i18n/", 6));
    pa_current.secure = 1;
    pa_current.local.sin_family = AF_INET;
    pa_current.local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    pa_current.local.sin_port = htons(CC2_TLS_PORT);
    pa_current.peer = pa_current.local;
    pa.mode = PA_ON;
    char token[65] = {0}, req[1024];
    if (!strcmp(argv[6], "user")) assert(pa_issue(pa_time(), token));
    int n = snprintf(req, sizeof(req),
        "%s %s HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nAccept-Encoding: %s\r\n"
        "%s%s%s%s%s%s\r\n", argv[2], argv[3], CC2_TLS_PORT, argv[4],
        token[0] ? "Cookie: __Host-cc2access=" : "", token, token[0] ? "\r\n" : "",
        argv[5][0] ? "If-None-Match: " : "", argv[5], argv[5][0] ? "\r\n" : "");
    assert(n > 0 && n < (int)sizeof(req));
    assert(!dispatch_client(fd, req, (size_t)n, "web", NULL, NULL, NULL));
    close(fd);
    return 0;
}
