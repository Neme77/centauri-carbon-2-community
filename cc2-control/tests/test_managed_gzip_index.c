/* Offline request harness for R4.26 signed slots. No network sockets. */
#define _GNU_SOURCE
#include <sys/socket.h>
#include <unistd.h>
#include <string.h>
#if !defined(CC2_MANAGED_GZIP_INDEX) || !CC2_MANAGED_GZIP_INDEX
#error Build the managed gzip variant for this test
#endif
static ssize_t capture_send(int fd, const void *buf, size_t n, int flags) {
    (void)flags;
    return write(fd, buf, n);
}
#define send capture_send
#define main cc2_control_main
#include "../src/main.c"
#undef main
#undef send
int main(int argc, char **argv) {
    if (argc != 3) return 2;
    serve_index(STDOUT_FILENO, argv[1], argv[2], strncmp(argv[2], "HEAD ", 5) == 0);
    return 0;
}
