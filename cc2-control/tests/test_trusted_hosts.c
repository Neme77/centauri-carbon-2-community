/* Use the real dispatcher over an unnamed socket pair with a synthetic
 * local address. No network listener, printer, or name resolution. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <assert.h>
#include <string.h>
static int fixture_address(int fd, struct sockaddr *out, socklen_t *size) {
    (void)fd;
    assert(*size >= sizeof(struct sockaddr_in));
    struct sockaddr_in local = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(0xc0000201)};
    *size = sizeof(local);
    memcpy(out, &local, *size);
    return 0;
}
#define CC2_HOSTS_DIR "trusted-fixture"
#define getsockname fixture_address
#define main unused_control_main
#include "../src/main.c"
#undef main
#undef getsockname

#define IP "192.0.2.1:8081"
#define SHORT "centauri-carbon-2:8081"
#define LONG "centauri-carbon-2.home.arpa:8081"
#define BOTH "[\"centauri-carbon-2\",\"centauri-carbon-2.home.arpa\"]"
#define EMPTY "{\"hosts\":[]}"
#define ADD "{\"previous\":[],\"hosts\":[\"Centauri-Carbon-2\",\"centauri-carbon-2.home.arpa\"]}"
#define REMOVE "{\"previous\":" BOTH ",\"hosts\":[]}"
#define LAN "X-CC2-LAN: simulated\r\nX-CC2-Request: 1\r\n"
#define EDIT "Origin: http://" IP "\r\n" LAN

static void check(const char *host, const char *headers, const char *body, int expected, const char *json) {
    static mqtt_client m;
    static console_state c;
    strcpy(m.password, "simulated");
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    char req[8192], reply[8192];
    int n = snprintf(req, sizeof req, "%s /api/trusted-hosts HTTP/1.1\r\nHost: %s\r\n"
        "%sContent-Length: %zu\r\n\r\n%s", body ? "POST" : "GET", host,
        headers, body ? strlen(body) : 0, body ? body : "");
    assert(n > 0 && n < (int)sizeof req);
    assert(!dispatch_client(pair[0], req, (size_t)n, ".", &m, &c, NULL));
    close(pair[0]);
    size_t size = 0;
    ssize_t r;
    while ((r = read(pair[1], reply + size, sizeof reply - 1 - size)) > 0) size += (size_t)r;
    assert(!r);
    close(pair[1]);
    reply[size] = '\0';
    int status;
    assert(sscanf(reply, "HTTP/%*s %d", &status) == 1 && status == expected);
    if (json) {
        char *payload = strstr(reply, "\r\n\r\n");
        assert(payload && !strncmp(payload + 4, json, strlen(json)) && !strcmp(payload + 4 + strlen(json), "\n"));
    }
}

int main(void) {
    alarm(30);
    trusted_load();
    check(IP, "", NULL, 200, EMPTY);
    check(SHORT, "", NULL, 403, NULL);
    check(LONG, "Origin: http://" LONG "\r\n", NULL, 403, NULL);
    check(IP, LAN, ADD, 400, NULL);
    check(IP, "Origin: http://" IP "\r\nX-CC2-Request: 1\r\n", ADD, 401, NULL);
    check(IP, EDIT "X-CC2-LAN: simulated\r\n", ADD, 401, NULL);
    check(IP, "Origin: http://" IP "\r\nX-CC2-LAN: simulated\r\n", ADD, 403, NULL);
    check(IP, EDIT "Content-Length: 42\r\n", ADD, 400, NULL);
    check(IP, EDIT, ADD, 200, "{\"hosts\":" BOTH "}");
    trusted_load();
    check(SHORT, "Origin: http://" SHORT "\r\n", NULL, 200, "{\"hosts\":" BOTH "}");
    check("CENTAURI-CARBON-2.HOME.ARPA:8081", "", NULL, 200, NULL);
    check(LONG, "Origin: http://" SHORT "\r\n", NULL, 403, NULL);
    check(LONG, "Origin: https://" LONG "\r\n", NULL, 403, NULL);
    check(LONG, "Host: " IP "\r\n", NULL, 403, NULL);
    check(LONG, "Sec-Fetch-Site: cross-site\r\n", NULL, 403, NULL);
    check("centauri-carbon-2", "", NULL, 403, NULL);
    check("centauri-carbon-2:8443", "", NULL, 403, NULL);
    check("centauri-carbon-2:08081", "", NULL, 403, NULL);
    check("x." LONG, "", NULL, 403, NULL);
    check("other.home.arpa:8081", "", NULL, 403, NULL);
    check("centauri-carbon-2.home.arpa.example:8081", "", NULL, 403, NULL);
    check(IP, EDIT, ADD, 409, NULL);
    const char *bad[] = {
        "\"\"", "\"*\"", "\"*.home.arpa\"", "\"router:8081\"", "\"https://router\"",
        "\"foo/bar\"", "\"user@printer\"", "\"-name\"", "\"name-\"", "\"name..lan\"",
        "\"printer.\"", "\"a b\"", "\"a\\u0000b\"", "\"localhost\"", "\"x.localhost\"",
        "\"127.0.0.1\"", "\"127.1\"", "\"0x7f000001\"", "\"[::1]\"", "\"a\", \"A\"",
        "\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"",
        "\"a\",\"b\",\"c\",\"d\",\"e\",\"f\",\"g\",\"h\",\"i\"", "123", "null", "[]", "{}"
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
        char doc[512];
        snprintf(doc, sizeof doc, "{\"hosts\":[%s],\"previous\":" BOTH "}", bad[i]);
        check(IP, EDIT, doc, 400, NULL);
    }
    check(IP, EDIT, "{\"hosts\":[],\"hosts\":[],\"previous\":" BOTH "}", 400, NULL);
    check(IP, EDIT, EMPTY, 400, NULL);
    check(SHORT, "", NULL, 200, "{\"hosts\":" BOTH "}");
    assert(!chmod(CC2_HOSTS_DIR, 0755));
    check(IP, EDIT, REMOVE, 507, NULL);
    assert(!chmod(CC2_HOSTS_DIR, 0700));
    check(LONG, "Origin: http://" LONG "\r\n" LAN, REMOVE, 200, EMPTY);
    check(SHORT, "", NULL, 403, NULL);
    trusted_load();
    check(LONG, "", NULL, 403, NULL);
    check(IP, "", NULL, 200, EMPTY);
    assert(!unlink(CC2_HOSTS_DIR "/" CC2_HOSTS_FILE));
    assert(!symlink("missing", CC2_HOSTS_DIR "/" CC2_HOSTS_FILE));
    trusted_load();
    check(IP, "", NULL, 503, NULL);
    check(IP, EDIT, ADD, 503, NULL);
    check(SHORT, "", NULL, 403, NULL);
    puts("PASS: #555 hostname settings, browser guard and persistence");
    return 0;
}
