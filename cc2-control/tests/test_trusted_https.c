/* Check the HTTPS listener's origin policy without opening a socket or
 * provisioning certificates. The endpoint is the snapshot taken at accept. */
#define CC2_PANEL_ACCESS 1
#include "../src/http_guard.h"
#include <assert.h>

#define NAME "printer.home.arpa"
#define POST "POST /api/trusted-hosts HTTP/1.1\r\nX-CC2-Request: 1\r\n"
#define HOST "Host: " NAME ":8443\r\n"
#define TLS "Origin: https://" NAME ":8443\r\n\r\n"

static int allowed(const char *request) {
    return http_browser_allowed(-1, request, "POST", "/api/trusted-hosts", 8443, NULL);
}

int main(void) {
    pa_current.secure = 1;
    pa_current.local.sin_family = AF_INET;
    pa_current.local.sin_addr.s_addr = htonl(0xc0000201);
    assert(!allowed(POST HOST TLS));
    assert(trusted_name(trusted_hosts.name[0], NAME));
    trusted_hosts.count = 1;
    assert(allowed(POST HOST TLS));
    assert(!allowed(POST HOST "Origin: http://" NAME ":8443\r\n\r\n"));
    assert(!allowed(POST HOST "Origin: https://printer:8443\r\n\r\n"));
    assert(!allowed(POST "Host: " NAME ":8081\r\nOrigin: https://" NAME ":8081\r\n\r\n"));
    assert(!allowed(POST HOST "Origin: https://" NAME ":8081\r\n\r\n"));
    assert(!allowed(POST HOST "Sec-Fetch-Site: cross-site\r\n" TLS));
    assert(!allowed(POST HOST "Origin: https://" NAME ":8443\r\n" TLS));
    assert(!pa_shared_crypto);
    puts("PASS: #555 exact HTTPS listener and origin");
    return 0;
}
