/* Spoolman sync: an optional bridge between the local spool library (spools.h)
 * and a self-hosted Spoolman server on the LAN. Spoolman is the inventory
 * source of truth for any spool you link to it (spool_entry.spoolman_id):
 * this module periodically pushes the grams spools.h has measured locally
 * (PUT /api/v1/spool/{id}/use) and pulls Spoolman's own material/colour/name/
 * remaining-weight back into the local entry, the same way a refill or an
 * edit made in Spoolman's own web UI would otherwise never reach the printer.
 *
 * Network I/O never runs on the main loop thread. spoolman_tick() -- called
 * from spools_tick(), same place the local library's own periodic save runs
 * -- snapshots what needs sending, then spawns one short-lived detached worker
 * thread if none is already in flight. The worker only ever writes into
 * spoolman_outbox under spoolman_outbox_mutex; spoolman_tick() is the only
 * place that drains the outbox back into the shared `spools` struct, so
 * `spools` itself is read or written only from the main thread.
 *
 * Accounting. Spoolman's /use ADDS use_weight to the spool's used weight; it is
 * a delta, not an absolute assignment, so sending the same grams twice charges
 * them twice. Three amounts are therefore kept per linked spool:
 *   spoolman_unsent    grams charged locally and not yet handed to a request;
 *   spoolman_inflight  grams handed to a request whose outcome is not known
 *                      yet (the connection dropped after the request was sent,
 *                      a 5xx, a truncated reply). Never sent again blindly;
 *   (sent)             grams Spoolman confirmed -- they leave both amounts.
 * Before every /use the worker reads Spoolman's used_weight; if the outcome of
 * the request is then unknown it reads it again (a later cycle at the latest)
 * and compares: used_weight grew by the grams -> it was applied; it did not ->
 * the grams go back to spoolman_unsent. If it changed in some other way, or the
 * baseline was lost (restart in the middle of a request), the grams are dropped
 * rather than risk charging them twice; the next pull brings the spool to
 * Spoolman's own figure anyway. Failures that cannot have reached Spoolman
 * (no connection, request not fully sent, a 4xx) simply stay in spoolman_unsent.
 * All three amounts are saved with the library, so a restart loses nothing.
 *
 * A pull sets the local remaining weight to Spoolman's figure minus what
 * Spoolman has not been told about yet (unsent + inflight), so usage charged
 * while a request was in flight is not undone by its reply. Every request is
 * tagged with the settings generation (spoolman_epoch) and the spool's link
 * generation (spoolman_gen); a reply that no longer matches is discarded. */

#define SPOOLMAN_TICK_MS 120000LL     /* same cadence as the local library's own autosave */
#define SPOOLMAN_TIMEOUT_S 5
/* One spool object read alone (GET /api/v1/spool/{id}, the reply to PUT .../use): as large as a page may be, so a spool
 * the list can carry (its page halves down to one spool) can also be read and sent alone. Kept on the heap. */
#define SPOOLMAN_BODY_MAX SPOOLMAN_PAGE_BODY_MAX
#define SPOOLMAN_HEADER_MAX 8192
#define SPOOLMAN_HOST_MAX 128
#define SPOOLMAN_PATH_MAX 128
#define SPOOLMAN_CATALOG_MAX 200
#define SPOOLMAN_TOLERANCE_G 0.05     /* used_weight comparisons, grams */
/* The auto-import reads the list in pages (GET /api/v1/spool?sort=id:asc&limit=..&offset=..): Spoolman's list has
 * no order unless one is asked for, and without `limit` it answers with everything at once. */
#define SPOOLMAN_PAGE_SIZE 20         /* spools asked for per page; halved when a page does not fit the buffer */
#define SPOOLMAN_PAGE_PARSE 64        /* spools read from one page, even from a server that ignores `limit` */
#define SPOOLMAN_PAGE_BODY_MAX 65536  /* one page; a longer reply is rejected, never cut */
#define SPOOLMAN_PAGES_MAX 64         /* requests per list pass: at most 1280 spools are looked at */
#define SPOOLMAN_REQUEST_MAX_MS 15000LL  /* whole request, connect to last byte (the 5 s timeout alone restarts per read) */
#define SPOOLMAN_CYCLE_MAX_MS 90000LL    /* whole sync cycle; what is left over is picked up by the next one */
#define SPOOLMAN_ORPHAN_MAX 8         /* linked spools reported as gone from Spoolman */
#define SPOOLMAN_SLOT_TEXT_MAX 47     /* a slot field value read from Spoolman (a label is at most 33); a longer one is "something else" */
#define SPOOLMAN_SLOT_FOREIGN_MAX 16  /* unlinked Spoolman spools still carrying a slot label, cleared per cycle */

/* spoolman_request() results below 100 (otherwise the HTTP status). */
#define SPOOLMAN_E_NOSEND (-1)    /* nothing was delivered (connect or send failed): the server cannot have acted */
#define SPOOLMAN_E_UNKNOWN (-2)   /* the request went out in full but no complete, well-formed reply came back */
#define SPOOLMAN_E_TOOBIG (-3)    /* the reply does not fit the caller's buffer */
#define SPOOLMAN_E_TIMEOUT (-4)   /* the request went out in full but the reply did not arrive in time: as UNKNOWN */

enum {
    SPOOLMAN_NONE,       /* no change to the accounting */
    SPOOLMAN_SENT,       /* /use confirmed (200, or used_weight grew by the grams) */
    SPOOLMAN_NOT_SENT,   /* definitely not applied: the grams go back to unsent */
    SPOOLMAN_AMBIGUOUS,  /* outcome unknown: the grams stay in flight, base recorded */
    SPOOLMAN_APPLIED,    /* an earlier ambiguous request turned out to be applied */
    SPOOLMAN_REQUEUE,    /* an earlier ambiguous request turned out not to be applied */
    SPOOLMAN_DROP,       /* cannot tell: the in-flight grams are never sent again; they go on the list as "unsure" */
    SPOOLMAN_MISSING     /* Spoolman answers 404 for the spool: the grams go on the list as "not found" */
};

/* What one Spoolman spool object says (parsed with the library's bounded parsers). */
typedef struct {
    char spoolman_id[SPOOLMAN_ID_MAX + 1];
    char name[SPOOL_TEXT_MAX + 1], brand[SPOOL_TEXT_MAX + 1], material[SPOOL_MATERIAL_MAX + 1], color[8];
    double remaining, used, net, density, tare;
    int have_remaining, have_used, have_nominal; /* net may be inferred on import only */
    int archived;       /* Spoolman's own flag; the list never contains archived spools, a single spool can be one */
    /* The slot extra field (spoolman_slot_parse_key), when the sync writes it: slot_read once the spool's `extra` object
     * was there; `slot` is the decoded choice ("" = no value); slot_other = a value that is not a short plain string. */
    int slot_read, slot_other;
    char slot[SPOOLMAN_SLOT_TEXT_MAX + 1];
    int slot2_read, slot2_other;                 /* the same for spoolman_slot_parse_key2, an earlier key */
    char slot2[SPOOLMAN_SLOT_TEXT_MAX + 1];
} spoolman_spool;

typedef struct {
    char spool_id[SPOOL_ID_LEN + 1];        /* the local spool this result is for; empty when is_new */
    char spoolman_id[SPOOLMAN_ID_MAX + 1];  /* the Spoolman spool it was for */
    unsigned epoch, gen;                    /* settings / link generation the request started under */
    int outcome;                            /* SPOOLMAN_* */
    double base;                            /* AMBIGUOUS: used_weight seen just before the request */
    int have_pull;                          /* a fresh read of the Spoolman spool came back (its weight may be missing) */
    int is_new;                             /* a Spoolman spool with no local entry yet -- create one */
    int missing;                            /* Spoolman answered 404 for the spool */
    int api_ok;                             /* ... and its list answered in this cycle, so only this spool is missing */
    int inventory_missing;                 /* independent GET 404 after a complete, readable list */
    int settle;                             /* the job settled an earlier request (its grams were in flight already) */
    spoolman_spool spool;                   /* the pull, or the spool to import */
} spoolman_result;

static pthread_mutex_t spoolman_outbox_mutex = PTHREAD_MUTEX_INITIALIZER;
static spoolman_result spoolman_outbox[SPOOLS_MAX * 2];   /* one result per linked spool, one per spool to import */
static int spoolman_outbox_count;
static int spoolman_worker_running;
/* Worker requests check this atomic flag without reading the main-thread store. */
static atomic_int spoolman_paused;
static long long spoolman_last_tick_ms;
static unsigned spoolman_inventory_cycle; /* main thread only. A skipped job breaks consecutive evidence. */

/* What the worker needs, copied out of `spools` under the main thread before
 * the worker starts -- the worker never touches `spools` directly. */
typedef struct {
    char spool_id[SPOOL_ID_LEN + 1];
    char spoolman_id[SPOOLMAN_ID_MAX + 1];
    unsigned gen;
    int slot;          /* the slot the spool sits in (0..3 Canvas, 4 external), -1 none: what its slot field should say */
    double send;       /* grams to hand to /use now (already moved to spoolman_inflight); 0 = pull only */
    int reconcile;     /* an earlier request is still unresolved: settle it, send nothing new */
    double inflight, base;
} spoolman_job;

typedef struct {
    char url[SPOOLMAN_URL_MAX + 1];
    char basic_auth[SPOOLMAN_AUTH_MAX + 1];
    unsigned epoch;
    int count;
    spoolman_job jobs[SPOOLS_MAX];
    int known_count;                                      /* every spoolman_id already linked locally */
    int free_slots;                                       /* room left in the local library for new spools */
    char known_ids[SPOOLS_MAX][SPOOLMAN_ID_MAX + 1];
    int slot_sync;                                        /* write the slot field this cycle (the setting is on) */
    int slot_skip;                                        /* ... but not now: SPOOLMAN_SLOT_TRACKING_OFF or _WAITING; 0 = write */
    char slot_key[SPOOLMAN_SLOT_KEY_MAX + 1];
    char slot_name[PRINTER_NAME_MAX + 1];
    char slot_labels[SPOOL_SLOTS][SPOOLMAN_SLOT_TEXT_MAX + 1];  /* spoolman_slot_labels_for(slot_name) */
    /* Earlier key/name pairs still to be cleaned (not the current pair). Their values under the current key are read with
     * it; one other key, slot_key2, is read per cycle as well. */
    int retired_count;
    struct {
        char key[SPOOLMAN_SLOT_KEY_MAX + 1], name[PRINTER_NAME_MAX + 1];
        char labels[SPOOL_SLOTS][SPOOLMAN_SLOT_TEXT_MAX + 1];
    } retired[SPOOLMAN_SLOT_RETIRED_MAX];
    char slot_key2[SPOOLMAN_SLOT_KEY_MAX + 1];            /* "" = none this cycle */
} spoolman_job_batch;

/* http://IPv4[:port][/base] only: no TLS stack is linked in, and no name is ever resolved. */
static int spoolman_parse_url(const char *url, char *host, size_t host_cap, int *port, char *base, size_t base_cap) {
    const char *p = url;
    if (!strncmp(p, "http://", 7)) p += 7;
    else return 0; /* no TLS stack is linked into cc2-control; Spoolman on the LAN is plain HTTP */
    if (!*p) return 0;
    const char *slash = strchr(p, '/');
    const char *host_end = slash ? slash : p + strlen(p);
    const char *colon = memchr(p, ':', (size_t)(host_end - p));
    size_t hn = (size_t)((colon ? colon : host_end) - p);
    if (hn == 0 || hn >= host_cap) return 0;
    memcpy(host, p, hn); host[hn] = 0;
    /* Only an IPv4 address is ever connected to (see spoolman_connect): a host name would be accepted here and then
     * fail every cycle without a word, so it is refused up front. */
    struct in_addr probe;
    if (inet_pton(AF_INET, host, &probe) != 1) return 0;
    /* The port is digits only: "80x" or "+80" is not a port. */
    *port = 80;
    if (colon) {
        const char *d = colon + 1;
        if (d == host_end || host_end - d > 5) return 0;
        for (; d < host_end; ++d) if (!isdigit((unsigned char)*d)) return 0;
        *port = atoi(colon + 1);
    }
    if (*port <= 0 || *port > 65535) return 0;
    size_t bn = slash ? strlen(slash) : 0;
    if (bn >= base_cap) return 0;
    /* The base path goes into the request line as it is, so it may hold only what a URL path may (RFC 3986): letters,
     * digits, -._~!$&'()*+,;=:@/ and %XX. A space, a control character, ? or # would change or cut the request. */
    for (size_t i = 0; i < bn; ++i) {
        unsigned char c = (unsigned char)slash[i];
        if (c == '%') {
            if (i + 2 >= bn || !isxdigit((unsigned char)slash[i + 1]) || !isxdigit((unsigned char)slash[i + 2])) return 0;
            i += 2;
        } else if (!isalnum(c) && !strchr("-._~!$&'()*+,;=:@/", c)) return 0;
    }
    if (slash) { memcpy(base, slash, bn); if (bn && base[bn - 1] == '/') --bn; }
    base[bn] = 0;
    return 1;
}

/* IP literal only -- Spoolman on the LAN is reached by address here, like
 * every other printer-side network target in this codebase. getaddrinfo's
 * NSS modules do not work reliably in this binary's static link, so a
 * hostname in the URL fails cleanly (connect fails) rather than resolving
 * unpredictably. */
static int spoolman_connect(const char *host, int port) {
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)port);
    if (inet_pton(AF_INET, host, &addr.sin_addr) != 1) return -1;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct timeval tv = {SPOOLMAN_TIMEOUT_S, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) { close(fd); return -1; }
    return fd;
}

/* Case-insensitive "starts with" for HTTP header names (ASCII only). */
static int spoolman_prefix_ci(const char *text, const char *prefix, size_t n) {
    for (size_t i = 0; i < n; ++i)
        if (tolower((unsigned char)text[i]) != tolower((unsigned char)prefix[i])) return 1;
    return 0;
}

/* One request/response over a fresh connection (Spoolman's own API is small
 * and infrequent here; a persistent connection is not worth the complexity).
 * `body` may be NULL (GET). Returns the HTTP status code (>= 100) once a complete reply was read -- its
 * headers parsed, and its body read in full according to Content-Length or chunked framing, or to the end of
 * the connection when neither is given -- with the body NUL-terminated in `reply`. Otherwise one of the
 * SPOOLMAN_E_* codes: a caller that sent a write must treat SPOOLMAN_E_UNKNOWN, SPOOLMAN_E_TIMEOUT and
 * SPOOLMAN_E_TOOBIG as "may have been applied". Nothing is ever cut: a reply that does not fit is TOOBIG.
 * The 5 s socket timeout restarts with every byte a slow server sends, so the whole reply also has to arrive
 * within spoolman_request_max_ms. `total` (may be NULL) receives the X-Total-Count header, or -1. */
static long long spoolman_request_max_ms = SPOOLMAN_REQUEST_MAX_MS;

/* While a reply comes in: once its header block is complete, 1, with `*head` set past it and `*length` set to its
 * Content-Length, or to -1 when it has none, has chunked framing, or the header block holds a NUL (the full parse after
 * the read rejects that). `raw` is NUL-terminated at `used`. */
static int spoolman_reply_head(const char *raw, size_t used, size_t *head, long *length) {
    *head = 0; *length = -1;
    for (size_t i = 0; i + 4 <= used && i < SPOOLMAN_HEADER_MAX; ++i)
        if (!memcmp(raw + i, "\r\n\r\n", 4)) { *head = i + 4; break; }
    if (!*head) return 0;
    if (memchr(raw, 0, *head)) return 1;
    long found = -1;
    for (size_t line = 0; line < *head;) {
        const char *eol = memchr(raw + line, '\n', *head - line);
        size_t len = eol ? (size_t)(eol - (raw + line)) : *head - line;
        if (len >= 18 && !spoolman_prefix_ci(raw + line, "transfer-encoding:", 18)) return 1;
        if (len >= 15 && !spoolman_prefix_ci(raw + line, "content-length:", 15)) {
            const char *v = raw + line + 15;
            while (*v == ' ' || *v == '\t') ++v;
            char *endp; errno = 0;
            long value = strtol(v, &endp, 10);
            if (endp == v || errno || value < 0) return 1;
            found = value;
        }
        line += len + 1;
    }
    *length = found;
    return 1;
}

static int spoolman_request_ex(const char *host, int port, const char *basic_auth, const char *method,
                               const char *path, const char *body, char *reply, size_t reply_cap, long *total) {
    if (reply_cap) reply[0] = 0;
    if (total) *total = -1;
    if (atomic_load(&spoolman_paused)) return SPOOLMAN_E_NOSEND;
    const long long give_up = monotonic_ms() + spoolman_request_max_ms;
    /* Room for the headers plus the body, with slack for chunk framing; + a NUL after what comes in, so no parse below
     * reads past it. Taken before anything goes out: no memory for it is then "not sent", not "may have been applied". */
    size_t raw_cap = SPOOLMAN_HEADER_MAX + reply_cap * 2 + 64, used = 0;
    char *raw = malloc(raw_cap + 1);
    if (!raw) return SPOOLMAN_E_NOSEND;
    raw[0] = 0;
    int fd = spoolman_connect(host, port);
    if (fd < 0) { free(raw); return SPOOLMAN_E_NOSEND; }
    char auth_header[256] = "";
    if (basic_auth[0]) {
        char encoded[200];
        size_t n = strlen(basic_auth), o = 0;
        static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (size_t i = 0; i < n && o + 4 < sizeof(encoded); i += 3) {
            uint32_t v = (uint32_t)(unsigned char)basic_auth[i] << 16;
            if (i + 1 < n) v |= (uint32_t)(unsigned char)basic_auth[i + 1] << 8;
            if (i + 2 < n) v |= (unsigned char)basic_auth[i + 2];
            encoded[o++] = table[(v >> 18) & 63]; encoded[o++] = table[(v >> 12) & 63];
            encoded[o++] = i + 1 < n ? table[(v >> 6) & 63] : '=';
            encoded[o++] = i + 2 < n ? table[v & 63] : '=';
        }
        encoded[o] = 0;
        snprintf(auth_header, sizeof(auth_header), "Authorization: Basic %s\r\n", encoded);
    }
    /* On the stack for the usual small request; a larger body (a field definition with many choices) on the heap. */
    char request_small[SPOOLMAN_PATH_MAX + 512], *request = request_small;
    size_t body_len = body ? strlen(body) : 0;
    size_t request_cap = sizeof(request_small), need = strlen(method) + strlen(path) + strlen(host) + strlen(auth_header) + body_len + 160;
    if (need > request_cap && !(request = malloc(need))) { close(fd); free(raw); return SPOOLMAN_E_NOSEND; }
    if (request != request_small) request_cap = need;
    int n = snprintf(request, request_cap,
        "%s %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n%sContent-Type: application/json\r\nContent-Length: %zu\r\n\r\n%s",
        method, path, host, auth_header, body_len, body ? body : "");
    int sent_all = n > 0 && (size_t)n < request_cap;
    const char *p = request; size_t left = sent_all ? (size_t)n : 0;
    while (left) {
        if (atomic_load(&spoolman_paused) || monotonic_ms() >= give_up) { sent_all = 0; break; }
        ssize_t sent = send(fd, p, left, MSG_NOSIGNAL);
        /* Part of a request is never acted on: the server waits for the rest of the declared body. */
        if (sent <= 0) { sent_all = 0; break; }
        p += sent; left -= (size_t)sent;
    }
    if (request != request_small) free(request);
    if (!sent_all) { close(fd); free(raw); return SPOOLMAN_E_NOSEND; }
    /* From here on the server may have acted. */
    int eof = 0, timed_out = 0, framed = 0;
    size_t framed_head = 0; long framed_length = -1;
    while (used < raw_cap) {
        long long remaining_ms = give_up - monotonic_ms();
        if (remaining_ms <= 0) { timed_out = 1; break; }
        long long slice = remaining_ms < SPOOLMAN_TIMEOUT_S * 1000LL ? remaining_ms : SPOOLMAN_TIMEOUT_S * 1000LL;
        struct timeval tv = {(time_t)(slice / 1000), (suseconds_t)(slice % 1000 * 1000)};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        ssize_t got = recv(fd, raw + used, raw_cap - used, 0);
        if (got < 0) { timed_out = errno == EAGAIN || errno == EWOULDBLOCK; break; }
        if (got == 0) { eof = 1; break; }
        used += (size_t)got;
        raw[used] = 0;
        /* Complete once the body has its Content-Length: a proxy that keeps the connection open despite "Connection:
         * close" must not hold every request until the timeout. */
        if (!framed) framed = spoolman_reply_head(raw, used, &framed_head, &framed_length);
        if (framed && framed_length >= 0 && used - framed_head >= (size_t)framed_length) break;
    }
    close(fd);
    int result = SPOOLMAN_E_UNKNOWN;
    size_t head = 0;
    for (size_t i = 0; i + 4 <= used && i < SPOOLMAN_HEADER_MAX; ++i)
        if (!memcmp(raw + i, "\r\n\r\n", 4)) { head = i + 4; break; }
    /* The headers are text. A NUL byte in them makes the reply malformed: strcspn() below stops at a NUL, the line
     * would never move past it, and the walk over the lines would spin for ever. The body may hold any byte. */
    if (head && memchr(raw, 0, head)) head = 0;
    int status = 0;
    if (head && used >= 12 && !memcmp(raw, "HTTP/1.", 7) && isdigit((unsigned char)raw[9]) &&
        isdigit((unsigned char)raw[10]) && isdigit((unsigned char)raw[11])) status = atoi(raw + 9);
    if (status < 100 || status > 599) goto done;
    {
        long content_length = -1;
        int chunked = 0;
        for (size_t line = strcspn(raw, "\n") + 1; line < head;) {
            size_t len = strcspn(raw + line, "\r\n");
            if (len >= 15 && !spoolman_prefix_ci(raw + line, "content-length:", 15)) {
                const char *v = raw + line + 15;
                while (*v == ' ' || *v == '\t') ++v;
                char *endp; errno = 0;
                long value = strtol(v, &endp, 10);
                if (endp == v || errno || value < 0) goto done;
                content_length = value;
            } else if (len >= 14 && !spoolman_prefix_ci(raw + line, "x-total-count:", 14)) {
                if (total) {
                    const char *v = raw + line + 14;
                    while (*v == ' ' || *v == '\t') ++v;
                    char *endp; errno = 0;
                    long value = strtol(v, &endp, 10);
                    if (endp != v && !errno && value >= 0) *total = value;
                }
            } else if (len >= 18 && !spoolman_prefix_ci(raw + line, "transfer-encoding:", 18)) {
                char value[64]; size_t vl = len - 18 < sizeof(value) - 1 ? len - 18 : sizeof(value) - 1;
                memcpy(value, raw + line + 18, vl); value[vl] = 0;
                for (char *c = value; *c; ++c) *c = (char)tolower((unsigned char)*c);
                chunked = strstr(value, "chunked") != NULL;
            }
            line += len; while (line < head && (raw[line] == '\r' || raw[line] == '\n')) ++line;
        }
        const char *data = raw + head;
        size_t have = used - head, out = 0;
        if (status < 200 || status == 204 || status == 304) {
            /* no body */
        } else if (chunked) {
            size_t at = 0; int finished = 0;
            while (at < have) {
                if (!isxdigit((unsigned char)data[at])) goto done;     /* strtoul would also take a space or a sign */
                char *endp; errno = 0;
                unsigned long size = strtoul(data + at, &endp, 16);
                if (endp == data + at) goto done;
                /* A chunk that cannot fit is too big, also when not all of it came in (the buffer fills up first): the
                 * caller can then ask for less, as for a reply with a Content-Length. */
                if (errno || size >= reply_cap - out) { result = SPOOLMAN_E_TOOBIG; goto done; }
                const char *eol = memchr(endp, '\n', have - (size_t)(endp - data));
                if (!eol) goto done;
                at = (size_t)(eol - data) + 1;
                if (!size) { finished = 1; break; }
                if (at + size + 2 > have) goto done;
                memcpy(reply + out, data + at, size); out += size;
                at += size;
                if (data[at] == '\r') ++at;
                if (at >= have || data[at] != '\n') goto done;
                ++at;
            }
            if (!finished) goto done;
        } else if (content_length >= 0) {
            if ((size_t)content_length + 1 > reply_cap) { result = SPOOLMAN_E_TOOBIG; goto done; }
            if (have < (size_t)content_length) goto done;      /* cut short */
            memcpy(reply, data, (size_t)content_length); out = (size_t)content_length;
        } else {
            /* Delimited by the end of the connection: only a clean end counts. */
            if (!eof) goto done;
            if (have + 1 > reply_cap) { result = SPOOLMAN_E_TOOBIG; goto done; }
            memcpy(reply, data, have); out = have;
        }
        reply[out] = 0;
        result = status;
    }
done:
    free(raw);
    if (result == SPOOLMAN_E_UNKNOWN && timed_out) result = SPOOLMAN_E_TIMEOUT;
    return result;
}

static int spoolman_request(const char *host, int port, const char *basic_auth, const char *method,
                            const char *path, const char *body, char *reply, size_t reply_cap) {
    return spoolman_request_ex(host, port, basic_auth, method, path, body, reply, reply_cap, NULL);
}

/* A JSON string's contents (escapes still in) as UTF-8 text. Spoolman's own JSON writer (Starlette, ensure_ascii off)
 * sends umlauts as UTF-8 and escapes only quotes, backslashes and control characters, but \uXXXX is valid JSON and
 * a proxy may use it. A surrogate pair is one character, a lone surrogate becomes U+FFFD, \u0000 is refused. */
static int spoolman_hex4(const char *in, int length, int at, unsigned int *out) {
    if (at < 0 || at + 4 > length) return 0;
    unsigned int value = 0;
    for (int k = 0; k < 4; ++k) {
        unsigned char c = (unsigned char)in[at + k];
        if (!isxdigit(c)) return 0;
        value = value * 16 + (unsigned int)(isdigit(c) ? c - '0' : tolower(c) - 'a' + 10);
    }
    *out = value;
    return 1;
}

static int spoolman_unescape(const char *in, int length, char *out, size_t cap) {
    size_t o = 0;
    for (int i = 0; i < length; ++i) {
        unsigned int cp = (unsigned char)in[i];
        if (in[i] != '\\') {                      /* plain text, UTF-8 included, goes through byte for byte */
            if (o + 1 >= cap) return 0;
            out[o++] = in[i];
            continue;
        }
        if (++i >= length) return 0;
        switch (in[i]) {
        case '"': cp = '"'; break;
        case '\\': cp = '\\'; break;
        case '/': cp = '/'; break;
        case 'b': cp = '\b'; break;
        case 'f': cp = '\f'; break;
        case 'n': cp = '\n'; break;
        case 'r': cp = '\r'; break;
        case 't': cp = '\t'; break;
        case 'u': {
            unsigned int high, low;
            if (!spoolman_hex4(in, length, i + 1, &high)) return 0;
            i += 4;
            cp = high;
            if (high >= 0xd800 && high <= 0xdbff) {
                if (i + 6 < length && in[i + 1] == '\\' && in[i + 2] == 'u' && spoolman_hex4(in, length, i + 3, &low) &&
                    low >= 0xdc00 && low <= 0xdfff) { cp = 0x10000 + ((high - 0xd800) << 10) + (low - 0xdc00); i += 6; }
                else cp = 0xfffd;
            } else if (high >= 0xdc00 && high <= 0xdfff) cp = 0xfffd;
            break;
        }
        default: return 0;
        }
        if (!cp) return 0;
        size_t need = cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
        if (o + need >= cap) return 0;
        if (need == 1) out[o++] = (char)cp;
        else if (need == 2) { out[o++] = (char)(0xc0 | (cp >> 6)); out[o++] = (char)(0x80 | (cp & 63)); }
        else if (need == 3) { out[o++] = (char)(0xe0 | (cp >> 12)); out[o++] = (char)(0x80 | ((cp >> 6) & 63)); out[o++] = (char)(0x80 | (cp & 63)); }
        else { out[o++] = (char)(0xf0 | (cp >> 18)); out[o++] = (char)(0x80 | ((cp >> 12) & 63)); out[o++] = (char)(0x80 | ((cp >> 6) & 63)); out[o++] = (char)(0x80 | (cp & 63)); }
    }
    out[o] = 0;
    return 1;
}

/* A flat Spoolman spool object -> the fields we use, each through the library's bounded parsers: numbers must
 * be finite and in range, texts must pass spool_text_ok. A field that fails is simply absent, never trusted. */
static int spoolman_text(const char *obj, const char *end, const char *key, char *out, size_t cap, size_t max, int empty_ok) {
    const char *raw; int length;
    if (json_member_raw_string(obj, end, key, &raw, &length) && length >= 0 && spoolman_unescape(raw, length, out, cap) &&
        spool_text_ok(out, max, empty_ok)) return 1;
    out[0] = 0;
    return 0;
}

/* RRGGBB, or RRGGBBAA with the transparency last: a spool has no transparency, so only the RGB is kept
 * (the alpha must still be hex). Any other length is not a colour we know. */
static int spoolman_colour(const char *hex, int length, char out[8]) {
    if (length != 6 && length != 8) return 0;
    for (int i = 0; i < length; ++i) if (!isxdigit((unsigned char)hex[i])) return 0;
    out[0] = '#';
    for (int i = 0; i < 6; ++i) out[i + 1] = (char)toupper((unsigned char)hex[i]);
    out[7] = 0;
    return 1;
}

/* A number member that must lie in [min, max]; absent, null or out of range leaves `out` untouched and returns 0. */
static int spoolman_number(const char *obj, const char *end, const char *key, double min, double max, double *out) {
    double value;
    if (!plates_member_double(obj, end, key, &value) || value < min || value > max) return 0;
    *out = value;
    return 1;
}

/* ---- the slot field: where each linked spool is, written to a Spoolman spool extra field ------------------ */

/* The choices of the field, by slot: the printer's name and the place, "CC2 Canvas 1" .. "CC2 External", so several
 * printers can share one Spoolman. They are values stored in Spoolman, not page text: never translated. */
typedef char spoolman_slot_label_set[SPOOL_SLOTS][SPOOLMAN_SLOT_TEXT_MAX + 1];
static void spoolman_slot_labels_for(const char *name, spoolman_slot_label_set out) {
    static const char *const place[SPOOL_SLOTS] = {"Canvas 1", "Canvas 2", "Canvas 3", "Canvas 4", "External"};
    for (int i = 0; i < SPOOL_SLOTS; ++i) snprintf(out[i], sizeof(out[i]), "%s %s", name, place[i]);
}
/* `labels` is a spoolman_slot_label_set, const or not (C11 does not convert between the two array pointers). */
static int spoolman_slot_label_in(const void *labels, const char *text) {
    const char (*set)[SPOOLMAN_SLOT_TEXT_MAX + 1] = (const char (*)[SPOOLMAN_SLOT_TEXT_MAX + 1])labels;
    for (int i = 0; text[0] && i < SPOOL_SLOTS; ++i) if (!strcmp(text, set[i])) return i;
    return -1;
}

/* The keys spoolman_parse_spool() reads from a spool's `extra`, or NULL: the slot key, and an earlier key whose values are
 * still to be removed. Per thread: only the sync worker and the field worker set them, for the cycle they run (the
 * catalog worker and the main thread never read the field). */
static _Thread_local const char *spoolman_slot_parse_key, *spoolman_slot_parse_key2;

/* Spoolman keeps an extra field value as JSON text inside a JSON string: a choice "CC2 Canvas 1" arrives as
 * "extra":{"cc2_slot":"\"CC2 Canvas 1\""}. A null or missing member is no value. `*read` once the object is there;
 * `*other` for a value that is not a short plain string (a number, a list, something too long). */
static void spoolman_parse_slot_key(const char *extra, const char *xe, const char *key, int *read, int *other,
                                    char out[SPOOLMAN_SLOT_TEXT_MAX + 1]) {
    *read = 1;
    const char *value = json_member(extra, xe, key);
    if (!value || !strncmp(value, "null", 4)) return;
    const char *raw; int length;
    char outer[SPOOLMAN_SLOT_TEXT_MAX * 2 + 8];
    size_t n;
    if (!json_member_raw_string(extra, xe, key, &raw, &length) || length < 0 ||
        !spoolman_unescape(raw, length, outer, sizeof(outer)) || (n = strlen(outer)) < 2 || outer[0] != '"' ||
        outer[n - 1] != '"' || json_string_end(outer, outer + n) != outer + n ||
        !spoolman_unescape(outer + 1, (int)n - 2, out, SPOOLMAN_SLOT_TEXT_MAX + 1)) {
        out[0] = 0; *other = 1;
    }
}
static void spoolman_parse_slot(const char *obj, const char *end, spoolman_spool *e) {
    const char *xe, *extra = json_member_object(obj, end, "extra", '{', &xe);
    if (!extra) return;
    spoolman_parse_slot_key(extra, xe, spoolman_slot_parse_key, &e->slot_read, &e->slot_other, e->slot);
    if (spoolman_slot_parse_key2)
        spoolman_parse_slot_key(extra, xe, spoolman_slot_parse_key2, &e->slot2_read, &e->slot2_other, e->slot2);
}

static int spoolman_parse_spool(const char *obj, const char *end, spoolman_spool *e) {
    memset(e, 0, sizeof(*e));
    double id;
    if (!plates_member_double(obj, end, "id", &id) || id < 1 || id > 999999999999999.0 || id != floor(id)) return 0;
    snprintf(e->spoolman_id, sizeof(e->spoolman_id), "%.0f", id);
    e->have_remaining = plates_member_double(obj, end, "remaining_weight", &e->remaining) &&
                        e->remaining >= -1e6 && e->remaining <= 25000;
    e->have_used = plates_member_double(obj, end, "used_weight", &e->used) && e->used >= 0 && e->used <= 1e7;
    double initial = 0, filament_weight = 0, spool_tare = 0, filament_tare = 0, vendor_tare = 0;
    int have_initial = spoolman_number(obj, end, "initial_weight", 0, 25000, &initial);
    int have_spool_tare = spoolman_number(obj, end, "spool_weight", 0, 5000, &spool_tare);
    int have_filament_weight = 0, have_filament_tare = 0, have_vendor_tare = 0;
    spools_bool_member(obj, end, "archived", &e->archived);
    const char *fe, *filament = json_member_object(obj, end, "filament", '{', &fe);
    if (filament) {
        spoolman_text(filament, fe, "material", e->material, sizeof(e->material), SPOOL_MATERIAL_MAX, 0);
        spoolman_text(filament, fe, "name", e->name, sizeof(e->name), SPOOL_TEXT_MAX, 1);
        const char *hex; int length;
        if (json_member_raw_string(filament, fe, "color_hex", &hex, &length) && length >= 0) spoolman_colour(hex, length, e->color);
        /* A multi-colour filament has no color_hex: its first colour is the main one ("FF0000,00FF00,0000FF"). */
        if (!e->color[0] && json_member_raw_string(filament, fe, "multi_color_hexes", &hex, &length) && length > 0) {
            const char *comma = memchr(hex, ',', (size_t)length);
            spoolman_colour(hex, comma ? (int)(comma - hex) : length, e->color);
        }
        /* The maker, as the brand: the same text checks as every other text from Spoolman. */
        const char *ve, *vendor = json_member_object(filament, fe, "vendor", '{', &ve);
        if (vendor) {
            spoolman_text(vendor, ve, "name", e->brand, sizeof(e->brand), SPOOL_TEXT_MAX, 0);
            have_vendor_tare = spoolman_number(vendor, ve, "empty_spool_weight", 0, 5000, &vendor_tare);
        }
        if (!plates_member_double(filament, fe, "density", &e->density) || e->density < 0.5 || e->density > 3)
            e->density = 0;
        have_filament_weight = spoolman_number(filament, fe, "weight", 1e-9, 25000, &filament_weight);
        have_filament_tare = spoolman_number(filament, fe, "spool_weight", 0, 5000, &filament_tare);
    }
    /* Spoolman computes remaining_weight itself: max(initial_weight - used, 0) when the spool has its own start
     * weight, else max(filament.weight - used, 0), else it leaves the field out. When the field is missing but
     * its inputs are there (an answer that was cut down on the way), the same rule gives the same number. */
    if (!e->have_remaining && e->have_used) {
        if (have_initial) { e->remaining = initial - e->used > 0 ? initial - e->used : 0; e->have_remaining = 1; }
        else if (have_filament_weight) { e->remaining = filament_weight - e->used > 0 ? filament_weight - e->used : 0; e->have_remaining = 1; }
    }
    /* A spool can override the filament's default. Only explicit weights can replace a linked
     * spool's capacity. A balance plus usage is an estimate for a new import only. */
    if (have_initial && initial >= 1 && initial <= 20000) e->net = initial;
    else if (have_filament_weight && filament_weight >= 1 && filament_weight <= 20000) e->net = filament_weight;
    e->have_nominal = e->net > 0;
    if (!e->have_nominal && e->have_remaining && e->have_used) {
        double estimate = e->remaining + e->used;
        if (estimate >= 1 && estimate <= 20000) e->net = estimate;
    }
    /* The empty spool's weight, as Spoolman resolves it: the spool's, else the filament's, else the maker's. */
    e->tare = have_spool_tare ? spool_tare : have_filament_tare ? filament_tare : have_vendor_tare ? vendor_tare : 0;
    if (spoolman_slot_parse_key) spoolman_parse_slot(obj, end, e);
    return 1;
}

/* elements: everything the list holds; parsed / bad: those looked at, read or not; consumed: how many of the first elements
 * were looked at (the rest, past the room for `max` spools, is left for the next page). */
typedef struct { int elements, parsed, bad, consumed; } spoolman_page_info;

/* A [...] list of spool objects, element by element: one that is not an object, or that cannot be read (no
 * valid id), is counted in `bad` and skipped -- it does not end the list. Returns how many were read (at most
 * `max`; any more are only counted in `elements`, and the next request has to start after `consumed`), or -1 when
 * the text is not a well-formed array. */
static int spoolman_parse_page(const char *json, spoolman_spool *out, int max, spoolman_page_info *info) {
    spoolman_page_info none; if (!info) info = &none;
    memset(info, 0, sizeof(*info));
    const char *end = json + strlen(json), *list = json_skip_space(json, end);
    if (list >= end || *list != '[') return -1;
    const char *list_end = json_container_end(list, end);
    if (!list_end) return -1;
    const char *p = json_skip_space(list + 1, list_end);
    int full = 0;
    while (p < list_end && *p != ']') {
        const char *item_end;
        if (*p == '{' || *p == '[') item_end = json_container_end(p, list_end);
        else if (*p == '"') item_end = json_string_end(p, list_end);
        else { item_end = p; while (item_end < list_end && *item_end != ',' && *item_end != ']') ++item_end; }
        if (!item_end) return -1;
        info->elements++;
        if (!full && *p == '{' && info->parsed >= max) full = 1;           /* no room for this one, nor for what follows */
        if (!full) {
            info->consumed++;
            if (*p == '{' && spoolman_parse_spool(p, item_end, &out[info->parsed])) info->parsed++;
            else info->bad++;
        }
        p = json_skip_space(item_end, list_end);
        if (p < list_end && *p == ',') p = json_skip_space(p + 1, list_end);
    }
    return info->parsed;
}

static int spoolman_parse_one(const char *json, spoolman_spool *out) {
    const char *end = json + strlen(json), *obj = json_skip_space(json, end);
    if (obj >= end || *obj != '{') return 0;
    const char *obj_end = json_container_end(obj, end);
    return obj_end && spoolman_parse_spool(obj, obj_end, out);
}

static pthread_mutex_t spoolman_catalog_mutex = PTHREAD_MUTEX_INITIALIZER;
static spoolman_spool spoolman_catalog[SPOOLMAN_CATALOG_MAX];
static int spoolman_catalog_count;
static int spoolman_catalog_loading;
static int spoolman_catalog_truncated;   /* Spoolman has more spools than the catalog holds */
static char spoolman_catalog_error[128] = "Not fetched yet";
/* The list and the error were read under one generation of the server settings (spoolman_generation()); under another
 * one they say nothing and are not served. A read that was started under an older generation, or that was overtaken
 * by a newer read, is dropped when it ends. All under spoolman_catalog_mutex. */
static int spoolman_catalog_valid;       /* something was stored (the generation below is meaningful) */
static unsigned spoolman_catalog_gen;    /* the generation the stored list belongs to */
static unsigned spoolman_catalog_job_gen;      /* the generation the latest read runs under */
static unsigned spoolman_catalog_serial;       /* the number of the latest read */

static void spoolman_stage(const spoolman_result *r) {
    pthread_mutex_lock(&spoolman_outbox_mutex);
    if (spoolman_outbox_count < (int)(sizeof(spoolman_outbox) / sizeof(spoolman_outbox[0])))
        spoolman_outbox[spoolman_outbox_count++] = *r;
    pthread_mutex_unlock(&spoolman_outbox_mutex);
}

/* ---- what the last sync cycle did: for GET /api/spoolman and one log line per change ------------------- */

enum {
    SPOOLMAN_R_NEVER, SPOOLMAN_R_OK, SPOOLMAN_R_UNREACHABLE, SPOOLMAN_R_UNAUTHORIZED, SPOOLMAN_R_FORBIDDEN,
    SPOOLMAN_R_NOT_FOUND, SPOOLMAN_R_SERVER, SPOOLMAN_R_REFUSED, SPOOLMAN_R_BAD_REPLY, SPOOLMAN_R_TOO_LARGE,
    SPOOLMAN_R_TIMEOUT, SPOOLMAN_R_BAD_URL
};
static const char *const spoolman_reason_name[] = {
    "never", "ok", "unreachable", "unauthorized", "forbidden", "not_found", "server_error", "refused",
    "bad_reply", "too_large", "timeout", "bad_url"
};

static int spoolman_reason_of(int code) {
    if (code == 200) return SPOOLMAN_R_OK;
    if (code == SPOOLMAN_E_NOSEND) return SPOOLMAN_R_UNREACHABLE;
    if (code == SPOOLMAN_E_UNKNOWN) return SPOOLMAN_R_BAD_REPLY;
    if (code == SPOOLMAN_E_TOOBIG) return SPOOLMAN_R_TOO_LARGE;
    if (code == SPOOLMAN_E_TIMEOUT) return SPOOLMAN_R_TIMEOUT;
    if (code == 401) return SPOOLMAN_R_UNAUTHORIZED;
    if (code == 403) return SPOOLMAN_R_FORBIDDEN;
    if (code == 404) return SPOOLMAN_R_NOT_FOUND;
    return code >= 500 ? SPOOLMAN_R_SERVER : SPOOLMAN_R_REFUSED;
}

/* What the catalog tells the page when the list could not be read. */
static const char *spoolman_reason_text(int reason) {
    return reason == SPOOLMAN_R_TOO_LARGE ? "Spoolman's spool list is too large to read" :
           reason == SPOOLMAN_R_BAD_REPLY ? "Spoolman sent an incomplete reply" :
           reason == SPOOLMAN_R_TIMEOUT ? "Spoolman did not answer in time" :
           reason == SPOOLMAN_R_UNREACHABLE ? "Could not reach Spoolman" : "Spoolman refused the request";
}

typedef struct {
    unsigned epoch;                 /* the server settings the cycle ran under */
    long long time;                 /* wall clock seconds when it ended; 0 = no cycle yet */
    int reason, http;               /* SPOOLMAN_R_*: the first thing that went wrong, or OK; the HTTP status if it had one */
    int pages, read, offered;       /* list requests made, spools read, new spools handed to the library */
    int unreadable, no_weight, library_full, too_large;   /* spools left out of the import, by reason */
    int no_material, no_colour;     /* imported spools that took the stand-in PLA / grey because Spoolman gave none usable */
    int archived_linked;            /* linked spools Spoolman has archived since (still synced, like any other) */
    int linked_no_weight;           /* linked spools whose weight Spoolman does not know (their text still syncs) */
    int inventory_complete;         /* reached the end without skipping or double-counting rows */
    int orphans;                    /* linked spools Spoolman answered 404 for while its list answered */
    int probe;                      /* 0 = the list was not asked yet, 1 = it answers, 2 = it does not (once per cycle) */
    char orphan_ids[SPOOLMAN_ORPHAN_MAX][SPOOLMAN_ID_MAX + 1];
    /* The slot field (separate from `reason`: a field Spoolman does not have is not a failed sync). */
    int slot_result, slot_http;     /* SPOOLMAN_SLOT_*: the first thing that stopped it, or OK; an HTTP status if it had one */
    int slot_written, slot_cleared; /* values set and values removed in this cycle */
    int slot_pending;               /* values that differ and were not written (stopped, out of time, settings changed) */
    char slot_choice[SPOOLMAN_SLOT_TEXT_MAX + 1];   /* CHOICE_MISSING: the first label the field does not offer */
} spoolman_status_t;

/* Earlier key/name pairs a cycle found nothing left of: the main thread takes them off the list. Under spoolman_outbox_mutex. */
static struct { unsigned epoch; spoolman_slot_identity id; } spoolman_retire_done[SPOOLMAN_SLOT_RETIRED_MAX];
static int spoolman_retire_done_count;
/* A field was created or completed: the next tick starts a cycle at once, so the values follow without waiting. */
static atomic_int spoolman_slot_kick;

enum {
    SPOOLMAN_SLOT_OFF,               /* the setting is off (no cycle wrote with it on) */
    SPOOLMAN_SLOT_NEVER,             /* on, but no cycle ran with it yet: only in GET /api/spoolman */
    SPOOLMAN_SLOT_OK,                /* every value that was read is what it should be */
    SPOOLMAN_SLOT_TRACKING_OFF,      /* spool tracking is off: the printer does not follow the trays, nothing is written */
    SPOOLMAN_SLOT_WAITING,           /* the address changed and the old connections wait for the user's choice */
    SPOOLMAN_SLOT_FIELD_MISSING,     /* Spoolman has no spool extra field with the key */
    SPOOLMAN_SLOT_FIELD_TYPE,        /* ... it has one, but not a single choice field */
    SPOOLMAN_SLOT_CHOICE_MISSING,    /* ... a choice field without one of the labels */
    SPOOLMAN_SLOT_CLEAR_UNSUPPORTED, /* Spoolman refuses null for a value (before 0.26): values are set but never cleared */
    SPOOLMAN_SLOT_REFUSED,           /* Spoolman refused a write, or answered with something else than was written */
    SPOOLMAN_SLOT_FAILED             /* no usable answer (network, timeout, 5xx): written again next cycle */
};
static const char *const spoolman_slot_result_name[] = {
    "off", "never", "ok", "tracking_off", "waiting", "field_missing", "field_type", "choice_missing", "clear_unsupported",
    "refused", "failed"
};

/* The settings generation as the main thread last set it: a slot write for a server the user has left is not sent. */
static atomic_uint spoolman_live_epoch;

static void spoolman_slot_note(spoolman_status_t *cy, int result, int http) {
    if (cy->slot_result != SPOOLMAN_SLOT_OK) return;
    cy->slot_result = result;
    cy->slot_http = http > 0 ? http : 0;
}

static pthread_mutex_t spoolman_status_mutex = PTHREAD_MUTEX_INITIALIZER;
static spoolman_status_t spoolman_status;
static int spoolman_log_count;     /* log lines written; the tests count them */

static void spoolman_note(spoolman_status_t *cy, int code) {
    int reason = spoolman_reason_of(code);
    if (reason == SPOOLMAN_R_OK || cy->reason != SPOOLMAN_R_OK) return;
    cy->reason = reason;
    cy->http = code > 0 ? code : 0;
}

/* One line when the outcome or the set of orphaned spools changes -- not one per cycle. Never the URL or login. */
static void spoolman_status_commit(const spoolman_status_t *now) {
    pthread_mutex_lock(&spoolman_status_mutex);
    spoolman_status_t old = spoolman_status;
    spoolman_status = *now;
    pthread_mutex_unlock(&spoolman_status_mutex);
    if (old.epoch != now->epoch) memset(&old, 0, sizeof(old));
    int first = !old.time;
    if (old.reason != now->reason && !(first && now->reason == SPOOLMAN_R_OK)) {
        spoolman_log_count++;
        if (now->http) fprintf(stderr, "Spoolman sync: %s (HTTP %d)\n", spoolman_reason_name[now->reason], now->http);
        else fprintf(stderr, "Spoolman sync: %s\n", spoolman_reason_name[now->reason]);
    }
    if (old.slot_result != now->slot_result &&
        (old.slot_result > SPOOLMAN_SLOT_OK || now->slot_result > SPOOLMAN_SLOT_OK)) {
        spoolman_log_count++;
        if (now->slot_http) fprintf(stderr, "Spoolman slot field: %s (HTTP %d)\n", spoolman_slot_result_name[now->slot_result], now->slot_http);
        else fprintf(stderr, "Spoolman slot field: %s\n", spoolman_slot_result_name[now->slot_result]);
    }
    int orphans_changed = old.orphans != now->orphans;
    for (int i = 0; !orphans_changed && i < now->orphans && i < SPOOLMAN_ORPHAN_MAX; ++i)
        orphans_changed = strcmp(old.orphan_ids[i], now->orphan_ids[i]) != 0;
    if (orphans_changed) {
        spoolman_log_count++;
        char ids[SPOOLMAN_ORPHAN_MAX * (SPOOLMAN_ID_MAX + 1) + 1] = "";
        size_t used = 0;
        for (int i = 0; i < now->orphans && i < SPOOLMAN_ORPHAN_MAX; ++i)
            used += (size_t)snprintf(ids + used, sizeof(ids) - used, "%s%s", i ? "," : "", now->orphan_ids[i]);
        fprintf(stderr, "Spoolman sync: %d linked spool(s) not found in Spoolman%s%s\n", now->orphans, ids[0] ? ": " : "", ids);
    }
}

/* GET /api/v1/spool/{id}. 1 = read and parsed; `code` (may be NULL) gets the request's result. */
static int spoolman_get_spool_ex(const char *host, int port, const char *base, const char *auth, const char *id,
                                 spoolman_spool *out, int *code) {
    char path[SPOOLMAN_PATH_MAX + 64], *reply = malloc(SPOOLMAN_BODY_MAX);
    snprintf(path, sizeof(path), "%s/api/v1/spool/%s", base, id);
    int status = reply ? spoolman_request(host, port, auth, "GET", path, NULL, reply, SPOOLMAN_BODY_MAX) : SPOOLMAN_E_NOSEND;
    if (code) *code = status;
    int ok = status == 200 && spoolman_parse_one(reply, out) && !strcmp(out->spoolman_id, id);
    free(reply);
    return ok;
}

static int spoolman_get_spool(const char *host, int port, const char *base, const char *auth, const char *id,
                              spoolman_spool *out) {
    return spoolman_get_spool_ex(host, port, base, auth, id, out, NULL);
}

/* Does Spoolman's list answer at all? A 404 for one spool only says the spool is gone when it does; a wrong base path
 * or a proxy that answers wrongly says 404 for everything. */
static int spoolman_list_answers(const char *host, int port, const char *base, const char *auth) {
    char path[SPOOLMAN_PATH_MAX + 64], *reply = malloc(SPOOLMAN_BODY_MAX);
    snprintf(path, sizeof(path), "%s/api/v1/spool?limit=1", base);
    int ok = reply && spoolman_request(host, port, auth, "GET", path, NULL, reply, SPOOLMAN_BODY_MAX) == 200;
    free(reply);
    return ok;
}

static long long spoolman_cycle_max_ms = SPOOLMAN_CYCLE_MAX_MS;
static int spoolman_rotate;   /* job the next cycle starts with, after one ran out of time; under spoolman_outbox_mutex */

/* Called for every spool of a list that was not seen before in this pass; returns 1 when nothing more is wanted. */
typedef int (*spoolman_spool_fn)(const spoolman_spool *e, void *ctx);

/* The whole spool list, a page at a time: sort=id:asc keeps the pages from overlapping or skipping (Spoolman
 * gives no order otherwise), limit/offset keep each reply small, and archived spools are not asked for. Each
 * spool is handed to `each` once. A spool that cannot be read is skipped and counted, not a reason to drop the rest.
 * Shared by the sync and by the catalog for "Send selected". */
static void spoolman_read_pages(const char *host, int port, const char *base, const char *auth, long long deadline,
                                spoolman_status_t *cy, spoolman_spool_fn each, void *ctx) {
    const int seen_cap = SPOOLMAN_PAGES_MAX * SPOOLMAN_PAGE_PARSE;
    char *body = malloc(SPOOLMAN_PAGE_BODY_MAX);
    spoolman_spool *page = malloc(sizeof(*page) * SPOOLMAN_PAGE_PARSE);
    unsigned long long *seen = malloc(sizeof(*seen) * (size_t)seen_cap);
    if (!body || !page || !seen) { free(body); free(page); free(seen); return; }
    int limit = SPOOLMAN_PAGE_SIZE, offset = 0, seen_count = 0, too_big_in_row = 0, done = 0;
    for (int request = 0; request < SPOOLMAN_PAGES_MAX; ++request) {
        if (monotonic_ms() >= deadline) { spoolman_note(cy, SPOOLMAN_E_TIMEOUT); break; }
        char path[SPOOLMAN_PATH_MAX + 96];
        snprintf(path, sizeof(path), "%s/api/v1/spool?sort=id:asc&limit=%d&offset=%d", base, limit, offset);
        long total;
        int status = spoolman_request_ex(host, port, auth, "GET", path, NULL, body, SPOOLMAN_PAGE_BODY_MAX, &total);
        if (status == SPOOLMAN_E_TOOBIG) {
            if (limit > 1) { limit = (limit + 1) / 2; continue; }        /* smaller pages */
            cy->too_large++; offset++;                                    /* one spool alone is too big: skip it */
            if (++too_big_in_row >= 3) { spoolman_note(cy, status); break; }
            continue;
        }
        too_big_in_row = 0;
        if (status != 200) { spoolman_note(cy, status); break; }
        spoolman_page_info info;
        if (spoolman_parse_page(body, page, SPOOLMAN_PAGE_PARSE, &info) < 0) { spoolman_note(cy, SPOOLMAN_E_UNKNOWN); break; }
        cy->pages++;
        cy->unreadable += info.bad;
        int fresh = 0;
        for (int i = 0; i < info.parsed; ++i) {
            const spoolman_spool *e = &page[i];
            unsigned long long id = strtoull(e->spoolman_id, NULL, 10);
            int dup = 0;
            for (int k = 0; k < seen_count && !dup; ++k) dup = seen[k] == id;
            if (dup || seen_count >= seen_cap) continue;
            seen[seen_count++] = id; fresh++; cy->read++;
            if (each(e, ctx)) done = 1;
        }
        offset += info.consumed;                                          /* only what was looked at: the rest comes with the next page */
        if (!info.elements || (total >= 0 ? offset >= total : info.elements < limit)) {
            cy->inventory_complete = !cy->unreadable && !cy->too_large && offset == seen_count &&
                info.consumed == info.elements && (total < 0 || offset == total);
            break;
        }
        if (info.parsed > 0 && !fresh) break;                             /* the same spools again: offset is not honoured */
        if (done) break;                                                  /* nothing more to learn */
    }
    free(body); free(page); free(seen);
}

/* What the sync does with each spool of the list: a linked one is kept in `listed` (so its own request can be
 * spared); a new one is handed to the library, up to what still fits there. */
/* An unlinked Spoolman spool carrying a value this printer wrote: `keys` bit 0 under the slot key, bit 1 under slot_key2. */
struct spoolman_slot_foreign { char id[SPOOLMAN_ID_MAX + 1]; int keys; };

/* Is `value`, read under `key`, one this printer wrote: a label of its current name under the current key, or a label of
 * an earlier pair under that pair's key? `*retired` (may be NULL) says it was an earlier pair's. */
static int spoolman_slot_ours(const spoolman_job_batch *b, const char *key, const char *value, int *retired) {
    if (retired) *retired = 0;
    if (!value[0]) return 0;
    if (!strcmp(key, b->slot_key) && spoolman_slot_label_in(b->slot_labels, value) >= 0) return 1;
    for (int i = 0; i < b->retired_count; ++i)
        if (!strcmp(key, b->retired[i].key) && spoolman_slot_label_in(b->retired[i].labels, value) >= 0) {
            if (retired) *retired = 1;
            return 1;
        }
    return 0;
}

typedef struct {
    const spoolman_job_batch *batch;
    spoolman_status_t *cy;
    spoolman_spool *listed;
    char *found;
    int staged, found_count;
    struct spoolman_slot_foreign *labelled; /* unlinked spools holding a label of this printer (may be NULL) */
    int labelled_count, labelled_over;
} spoolman_pass;

static int spoolman_pass_spool(const spoolman_spool *e, void *ctx) {
    spoolman_pass *ps = ctx;
    const spoolman_job_batch *batch = ps->batch;
    spoolman_status_t *cy = ps->cy;
    int linked = -1;
    for (int k = 0; k < batch->known_count; ++k)
        if (!strcmp(batch->known_ids[k], e->spoolman_id)) { linked = k; break; }
    /* Not linked here, yet it holds a label of this printer (its own name in the labels says so): the value is stale. */
    if (linked < 0 && ps->labelled) {
        int keys = (e->slot_read && !e->slot_other && spoolman_slot_ours(batch, batch->slot_key, e->slot, NULL)) |
                   (batch->slot_key2[0] && e->slot2_read && !e->slot2_other &&
                    spoolman_slot_ours(batch, batch->slot_key2, e->slot2, NULL)) << 1;
        if (keys && ps->labelled_count < SPOOLMAN_SLOT_FOREIGN_MAX) {
            snprintf(ps->labelled[ps->labelled_count].id, SPOOLMAN_ID_MAX + 1, "%s", e->spoolman_id);
            ps->labelled[ps->labelled_count++].keys = keys;
        } else if (keys) ps->labelled_over = 1;
    }
    if (linked >= 0) {
        if (!ps->found[linked]) { ps->listed[linked] = *e; ps->found[linked] = 1; ps->found_count++; }
    } else if (e->archived) {
        /* the list does not contain these; a proxy that adds them is not a reason to import them */
    } else if (!e->have_remaining) cy->no_weight++;
    else if (ps->staged >= batch->free_slots) cy->library_full++;
    else {
        spoolman_result r; memset(&r, 0, sizeof(r));
        r.is_new = 1; r.epoch = batch->epoch; r.have_pull = 1;
        r.spool = *e;
        snprintf(r.spoolman_id, sizeof(r.spoolman_id), "%s", e->spoolman_id);
        spoolman_stage(&r);
        ps->staged++; cy->offered++;
        if (!e->material[0]) cy->no_material++;
        if (!e->color[0]) cy->no_colour++;
    }
    /* With earlier pairs to clean, the whole list is read: only a full pass can say none of their values is left. */
    return !batch->retired_count && ps->staged >= batch->free_slots && ps->found_count == batch->known_count;
}

static int spoolman_list_pass(const char *host, int port, const char *base, const spoolman_job_batch *batch,
                              long long deadline, spoolman_status_t *cy, spoolman_spool *listed, char *found,
                              struct spoolman_slot_foreign *labelled, int *labelled_over) {
    spoolman_pass ps = {batch, cy, listed, found, 0, 0, labelled, 0, 0};
    spoolman_read_pages(host, port, base, batch->basic_auth, deadline, cy, spoolman_pass_spool, &ps);
    if (labelled_over) *labelled_over = ps.labelled_over;
    return ps.labelled_count;
}

/* One job that sends or settles usage: unchanged accounting, see the top of this file. */
static void spoolman_run_job(const spoolman_job_batch *batch, int index, const char *host, int port, const char *base,
                             spoolman_status_t *cy, const spoolman_spool *listed_entry, spoolman_spool *fresh) {
    spoolman_result r; memset(&r, 0, sizeof(r));
    const spoolman_job *job = &batch->jobs[index];
    snprintf(r.spool_id, sizeof(r.spool_id), "%s", job->spool_id);
    snprintf(r.spoolman_id, sizeof(r.spoolman_id), "%s", job->spoolman_id);
    r.epoch = batch->epoch; r.gen = job->gen;
    r.settle = job->reconcile;
    const char *sid = job->spoolman_id;
    spoolman_spool before, after;
    int have_before, code = 0;
    if (listed_entry && !job->send && !job->reconcile) { before = *listed_entry; have_before = 1; }
    else have_before = spoolman_get_spool_ex(host, port, base, batch->basic_auth, sid, &before, &code);
    if (!have_before) {
        if (code == 404) {
            r.missing = 1;
            if (!cy->probe) cy->probe = spoolman_list_answers(host, port, base, batch->basic_auth) ? 1 : 2;
            r.api_ok = cy->probe == 1;
            /* Usage runs before the list. A /use 404 is never evidence for changing inventory. */
            r.inventory_missing = !job->send && !job->reconcile && r.api_ok && cy->inventory_complete && cy->reason == SPOOLMAN_R_OK;
            if (r.api_ok) {
                if (cy->orphans < SPOOLMAN_ORPHAN_MAX) snprintf(cy->orphan_ids[cy->orphans], SPOOLMAN_ID_MAX + 1, "%s", sid);
                cy->orphans++;
            } else spoolman_note(cy, code);
        } else if (code != 200) spoolman_note(cy, code);
    }
    const spoolman_spool *pull = have_before ? &before : NULL;
    if (job->reconcile) {
        /* An earlier /use has an unknown outcome: read Spoolman's used weight and decide, send nothing new. */
        if (!have_before && code == 404) r.outcome = SPOOLMAN_MISSING;
        else if (have_before && before.have_used) {
            double base_used = job->base, grams = job->inflight, tol = SPOOLMAN_TOLERANCE_G;
            if (base_used < 0) r.outcome = SPOOLMAN_DROP;
            else if (before.used >= base_used + grams - tol) r.outcome = SPOOLMAN_APPLIED;
            else if (before.used <= base_used + tol) r.outcome = SPOOLMAN_REQUEUE;
            else r.outcome = SPOOLMAN_DROP;
        }
    } else if (job->send > 0) {
        double grams = job->send;
        if (!have_before || !before.have_used) {
            /* could not even read the baseline: nothing was sent; a spool Spoolman does not have goes on the list */
            r.outcome = !have_before && code == 404 ? SPOOLMAN_MISSING : SPOOLMAN_NOT_SENT;
        } else {
            char body[64], path[SPOOLMAN_PATH_MAX + 64], *reply = malloc(SPOOLMAN_BODY_MAX);
            snprintf(body, sizeof(body), "{\"use_weight\":%.3f}", grams);
            snprintf(path, sizeof(path), "%s/api/v1/spool/%s/use", base, sid);
            int status = reply ? spoolman_request(host, port, batch->basic_auth, "PUT", path, body, reply, SPOOLMAN_BODY_MAX)
                               : SPOOLMAN_E_NOSEND;
            free(reply);
            if (status == 200) r.outcome = SPOOLMAN_SENT;
            else if (status == 404) { r.outcome = SPOOLMAN_MISSING; r.missing = 1; r.api_ok = 1; }   /* it was read a moment ago */
            else if (status == SPOOLMAN_E_NOSEND || (status >= 300 && status < 500)) r.outcome = SPOOLMAN_NOT_SENT;
            else r.outcome = SPOOLMAN_AMBIGUOUS;      /* 5xx, cut-off or unreadable reply: it may have been applied */
            if (status != 200) spoolman_note(cy, status);
            if (r.outcome != SPOOLMAN_NOT_SENT && r.outcome != SPOOLMAN_MISSING) {
                int have_after = spoolman_get_spool(host, port, base, batch->basic_auth, sid, &after);
                pull = have_after ? &after : NULL;
                r.base = before.used;
                /* Applied is certain when Spoolman's used weight has grown by the grams. Not applied is not
                 * certain yet -- the request may still be running -- so that is left for a later cycle. */
                if (r.outcome == SPOOLMAN_AMBIGUOUS && have_after && after.have_used &&
                    after.used >= before.used + grams - SPOOLMAN_TOLERANCE_G) r.outcome = SPOOLMAN_SENT;
            }
        }
    }
    if (pull && fresh) *fresh = *pull;      /* the newest read of the spool, for the slot field */
    if (pull) {
        r.have_pull = 1; r.spool = *pull;
        if (pull->archived) cy->archived_linked++;
        if (!pull->have_remaining) cy->linked_no_weight++;
    }
    /* A spool that could not be read is reported too (nothing changes): it ends a run of 404 answers. */
    if (r.outcome != SPOOLMAN_NONE || r.have_pull || r.missing || !have_before) spoolman_stage(&r);
}

/* The spool extra field definitions, GET /api/v1/field/spool, into a heap buffer the caller frees. NULL with `*code` set
 * when they could not be read (`*code` is 200 for an answer that is not a list). */
static char *spoolman_fields_get(const char *host, int port, const char *base, const char *auth, int *code,
                                 const char **list, const char **list_end) {
    char path[SPOOLMAN_PATH_MAX + 64], *reply = malloc(SPOOLMAN_BODY_MAX);
    snprintf(path, sizeof(path), "%s/api/v1/field/spool", base);
    *code = reply ? spoolman_request(host, port, auth, "GET", path, NULL, reply, SPOOLMAN_BODY_MAX) : SPOOLMAN_E_NOSEND;
    const char *end = reply ? reply + strlen(reply) : NULL, *l = reply ? json_skip_space(reply, end) : NULL;
    *list = l;
    *list_end = *code == 200 && l < end && *l == '[' ? json_container_end(l, end) : NULL;
    if (!*list_end) { free(reply); return NULL; }
    return reply;
}

/* The definition of `key` in that list, or NULL; [*f, *f_end) is the object. */
static const char *spoolman_field_find(const char *list, const char *list_end, const char *key, const char **f_end) {
    for (const char *f = json_next_element(list, list_end); f;) {
        const char *e = json_container_end(f, list_end);
        if (!e) return NULL;
        const char *raw; int length;
        if (json_member_raw_string(f, e, "key", &raw, &length) && (size_t)length == strlen(key) && !memcmp(raw, key, (size_t)length)) {
            *f_end = e;
            return f;
        }
        f = json_next_element(e, list_end);
    }
    return NULL;
}

/* A single choice field? Then the labels it offers are marked in `offered` and 1 is returned. */
static int spoolman_field_choices(const char *f, const char *f_end, const void *labels, int offered[SPOOL_SLOTS]) {
    const char *raw; int length, multi = 0;
    const char *ce = NULL, *choices = json_member_object(f, f_end, "choices", '[', &ce);
    memset(offered, 0, sizeof(int) * SPOOL_SLOTS);
    if (!json_member_raw_string(f, f_end, "field_type", &raw, &length) || length != 6 || memcmp(raw, "choice", 6) ||
        (spools_bool_member(f, f_end, "multi_choice", &multi) && multi) || !choices) return 0;
    for (const char *c = json_skip_space(choices + 1, ce); c < ce && *c == '"';) {
        const char *c_end = json_string_end(c, ce);
        if (!c_end) break;
        char text[SPOOLMAN_SLOT_TEXT_MAX + 1];
        if (spoolman_unescape(c + 1, (int)(c_end - c - 2), text, sizeof(text))) {
            int k = spoolman_slot_label_in(labels, text);
            if (k >= 0) offered[k] = 1;
        }
        c = json_skip_space(c_end, ce);
        if (c < ce && *c == ',') c = json_skip_space(c + 1, ce);
    }
    return 1;
}

/* Does Spoolman have the slot field, as a single choice field offering every label of this printer? Returns
 * SPOOLMAN_SLOT_OK, or what is wrong (FIELD_MISSING, FIELD_TYPE, CHOICE_MISSING with `missing`, FAILED with `*code`).
 * `*key2_exists` (may be NULL) says whether a field with `key2` is still there. */
static int spoolman_slot_field_check(const char *host, int port, const char *base, const char *auth, const char *key,
                                     const void *labels, const char *key2, int *key2_exists,
                                     char missing[SPOOLMAN_SLOT_TEXT_MAX + 1], int *code) {
    const char *list, *list_end, *f_end;
    missing[0] = 0;
    if (key2_exists) *key2_exists = 1;
    char *reply = spoolman_fields_get(host, port, base, auth, code, &list, &list_end);
    if (!reply) return SPOOLMAN_SLOT_FAILED;
    if (key2_exists && key2 && key2[0]) *key2_exists = spoolman_field_find(list, list_end, key2, &f_end) != NULL;
    const char *f = spoolman_field_find(list, list_end, key, &f_end);
    int result = SPOOLMAN_SLOT_FIELD_MISSING, offered[SPOOL_SLOTS];
    if (f) {
        result = spoolman_field_choices(f, f_end, labels, offered) ? SPOOLMAN_SLOT_OK : SPOOLMAN_SLOT_FIELD_TYPE;
        for (int k = 0; result == SPOOLMAN_SLOT_OK && k < SPOOL_SLOTS; ++k)
            if (!offered[k]) {
                result = SPOOLMAN_SLOT_CHOICE_MISSING;
                snprintf(missing, SPOOLMAN_SLOT_TEXT_MAX + 1, "%s", ((const char (*)[SPOOLMAN_SLOT_TEXT_MAX + 1])labels)[k]);
            }
    }
    free(reply);
    return result;
}

/* One value written: PATCH /api/v1/spool/{id} with only that key in `extra`. Spoolman (0.22 and later) merges `extra`
 * per key, so the spool's other extra fields are not part of the request and cannot be lost or overwritten with an old
 * copy; null removes the value (0.26 and later; before, 422). The reply is the spool: it must say what was written.
 * `second`: the key is spoolman_slot_parse_key2. Returns the HTTP status, a SPOOLMAN_E_* code, or 0 for a 200 whose
 * reply does not show the value. Labels and keys are plain ASCII (printer_name_valid, spoolman_slot_key_ok). */
static int spoolman_slot_write(const char *host, int port, const char *base, const char *auth, const char *key, int second,
                               const char *spoolman_id, const char *label) {
    char path[SPOOLMAN_PATH_MAX + 64], body[SPOOLMAN_SLOT_KEY_MAX + SPOOLMAN_SLOT_TEXT_MAX + 64], *reply = malloc(SPOOLMAN_BODY_MAX);
    if (!reply) return SPOOLMAN_E_NOSEND;
    snprintf(path, sizeof(path), "%s/api/v1/spool/%s", base, spoolman_id);
    if (label) snprintf(body, sizeof(body), "{\"extra\":{\"%s\":\"\\\"%s\\\"\"}}", key, label);
    else snprintf(body, sizeof(body), "{\"extra\":{\"%s\":null}}", key);
    int status = spoolman_request(host, port, auth, "PATCH", path, body, reply, SPOOLMAN_BODY_MAX);
    if (status == 200) {
        spoolman_spool after;
        int ok = spoolman_parse_one(reply, &after) && !strcmp(after.spoolman_id, spoolman_id);
        if (ok && second) ok = after.slot2_read && !after.slot2_other && !strcmp(after.slot2, label ? label : "");
        else if (ok) ok = after.slot_read && !after.slot_other && !strcmp(after.slot, label ? label : "");
        if (!ok) status = 0;
    }
    free(reply);
    return status;
}

/* 4. The slot field: for every linked spool read in this cycle, the label of the slot it sits in, or no value when it sits
 * in none. Only a value this printer wrote is removed (a label with its name, or with an earlier name or under an earlier
 * key): a choice the user added, or another printer's label, is theirs. Unlinked spools holding one of these lose it.
 * Nothing is written for a spool that was not read in this cycle, and only what differs is written, so a cycle after a
 * write writes nothing and a missed write is made by the next cycle. `full`: this cycle read every linked spool and the
 * whole list; only then can it say that no value of an earlier pair is left. */
typedef struct { const char *sid; int second; int want; int retired; } spoolman_slot_item;
static void spoolman_slot_pass(const spoolman_job_batch *batch, const char *host, int port, const char *base, long long deadline,
                               spoolman_status_t *cy, const spoolman_spool *current, const char *have,
                               const struct spoolman_slot_foreign *labelled, int labelled_count, int full) {
    if (!batch->slot_sync) return;
    if (batch->slot_skip) { cy->slot_result = batch->slot_skip; return; }
    cy->slot_result = SPOOLMAN_SLOT_OK;
    /* What differs, in job order, then the unlinked spools. */
    const int cap = batch->count * 2 + labelled_count * 2 + 1;
    spoolman_slot_item *items = malloc(sizeof(*items) * (size_t)cap);
    if (!items) { cy->slot_result = SPOOLMAN_SLOT_FAILED; return; }
    int n_items = 0;
    for (int n = 0; n < batch->count; ++n) {
        const spoolman_spool *e = &current[n];
        if (!have[n]) { full = 0; continue; }
        int want = batch->jobs[n].slot, retired;
        if (e->slot_read) {
            if (want >= 0 ? e->slot_other || strcmp(e->slot, batch->slot_labels[want])
                          : !e->slot_other && spoolman_slot_ours(batch, batch->slot_key, e->slot, &retired))
                items[n_items++] = (spoolman_slot_item){batch->jobs[n].spoolman_id, 0, want, want < 0 && retired};
        } else full = 0;
        if (batch->slot_key2[0] && e->slot2_read && !e->slot2_other && spoolman_slot_ours(batch, batch->slot_key2, e->slot2, NULL))
            items[n_items++] = (spoolman_slot_item){batch->jobs[n].spoolman_id, 1, -1, 1};
    }
    for (int n = 0; n < labelled_count; ++n) {
        if (labelled[n].keys & 1) items[n_items++] = (spoolman_slot_item){labelled[n].id, 0, -1, 1};
        if (labelled[n].keys & 2) items[n_items++] = (spoolman_slot_item){labelled[n].id, 1, -1, 1};
    }
    int checked = 0, no_clear = 0, stop = 0, key2_exists = 1, retired_left = 0;
    for (int i = 0; i < n_items; ++i) {
        const spoolman_slot_item *it = &items[i];
        int written = 0;
        if (stop || (it->want < 0 && no_clear) || (it->second && !key2_exists)) goto next;
        /* Not for a server the user has left, not while paused, not past the cycle's time. */
        if (atomic_load(&spoolman_live_epoch) != batch->epoch || atomic_load(&spoolman_paused) || monotonic_ms() >= deadline) {
            stop = 1; goto next;
        }
        if (!checked) {
            char missing[SPOOLMAN_SLOT_TEXT_MAX + 1]; int code;
            int field = spoolman_slot_field_check(host, port, base, batch->basic_auth, batch->slot_key, batch->slot_labels,
                                                  batch->slot_key2, &key2_exists, missing, &code);
            checked = 1;
            if (field != SPOOLMAN_SLOT_OK) {
                spoolman_slot_note(cy, field, field == SPOOLMAN_SLOT_FAILED ? code : 0);
                snprintf(cy->slot_choice, sizeof(cy->slot_choice), "%s", missing);
                stop = 1; goto next;
            }
            if (it->second && !key2_exists) goto next;   /* the earlier field is gone, and with it its values */
        }
        {
            int status = spoolman_slot_write(host, port, base, batch->basic_auth, it->second ? batch->slot_key2 : batch->slot_key,
                                             it->second, it->sid, it->want >= 0 ? batch->slot_labels[it->want] : NULL);
            if (status == 200) { written = 1; if (it->want >= 0) cy->slot_written++; else cy->slot_cleared++; }
            else if (status == 404) written = 1;     /* gone from Spoolman: the sync's own 404 handling deals with the link */
            else if (it->want < 0 && status == 422) {
                /* Spoolman before 0.26 cannot remove a value: setting still works, removing is not tried again this cycle. */
                spoolman_slot_note(cy, SPOOLMAN_SLOT_CLEAR_UNSUPPORTED, status);
                no_clear = 1;
            } else if (status == 0 || (status >= 400 && status < 500)) {
                spoolman_slot_note(cy, SPOOLMAN_SLOT_REFUSED, status);
                stop = 1;
            } else {
                spoolman_slot_note(cy, SPOOLMAN_SLOT_FAILED, status);
                stop = 1;
            }
        }
    next:
        if (!written && !(it->second && !key2_exists)) { cy->slot_pending++; if (it->retired) retired_left++; }
    }
    free(items);
    /* The earlier pairs this cycle covered (the slot key and slot_key2): none of their values is left, or their field is
     * gone. The main thread takes them off the list. */
    pthread_mutex_lock(&spoolman_outbox_mutex);
    for (int r = 0; r < batch->retired_count; ++r) {
        int own_key = !strcmp(batch->retired[r].key, batch->slot_key), second = !strcmp(batch->retired[r].key, batch->slot_key2);
        int done = (second && checked && !key2_exists) || ((own_key || second) && full && !retired_left && !stop &&
                   cy->slot_result == SPOOLMAN_SLOT_OK);
        if (done && spoolman_retire_done_count < SPOOLMAN_SLOT_RETIRED_MAX) {
            spoolman_retire_done[spoolman_retire_done_count].epoch = batch->epoch;
            snprintf(spoolman_retire_done[spoolman_retire_done_count].id.key, SPOOLMAN_SLOT_KEY_MAX + 1, "%s", batch->retired[r].key);
            snprintf(spoolman_retire_done[spoolman_retire_done_count].id.name, PRINTER_NAME_MAX + 1, "%s", batch->retired[r].name);
            spoolman_retire_done_count++;
        }
    }
    pthread_mutex_unlock(&spoolman_outbox_mutex);
}

/* ---- "Create field in Spoolman": the slot field, made or completed from the Spoolman card ------------------ */

enum { SPOOLMAN_FIELD_NONE, SPOOLMAN_FIELD_CREATED, SPOOLMAN_FIELD_UPDATED, SPOOLMAN_FIELD_ALREADY, SPOOLMAN_FIELD_TYPE,
       SPOOLMAN_FIELD_REFUSED, SPOOLMAN_FIELD_FAILED };
static const char *const spoolman_field_result_name[] = {"none", "created", "updated", "already", "field_type", "refused", "failed"};
static pthread_mutex_t spoolman_field_mutex = PTHREAD_MUTEX_INITIALIZER;
static int spoolman_field_busy, spoolman_field_result, spoolman_field_http, spoolman_field_added;
static unsigned spoolman_field_gen;     /* the generation of the server settings the last result belongs to */
typedef struct {
    char url[SPOOLMAN_URL_MAX + 1], auth[SPOOLMAN_AUTH_MAX + 1], key[SPOOLMAN_SLOT_KEY_MAX + 1];
    spoolman_slot_label_set labels;
    unsigned gen;
} spoolman_field_job;
#define SPOOLMAN_FIELD_BODY_MAX 16384   /* a field definition sent back with its choices; a larger one is refused here */

/* The new field: POST /api/v1/field/spool/{key}, a single choice field with the five labels. An existing one: the same
 * request with its own name, order, default and choices, and the missing labels added at the end. Spoolman only adds
 * choices (it refuses to remove one or to change the type), so nothing of the existing field is lost. */
static int spoolman_field_make(const spoolman_field_job *job, const char *host, int port, const char *base, int *http, int *added) {
    const char *list, *list_end, *f_end;
    *added = 0;
    char *fields = spoolman_fields_get(host, port, base, job->auth, http, &list, &list_end);
    if (!fields) return *http >= 400 && *http < 500 ? SPOOLMAN_FIELD_REFUSED : SPOOLMAN_FIELD_FAILED;
    const char *f = spoolman_field_find(list, list_end, job->key, &f_end);
    int offered[SPOOL_SLOTS] = {0}, result = SPOOLMAN_FIELD_FAILED;
    char *body = malloc(SPOOLMAN_FIELD_BODY_MAX);
    size_t used = 0;
    if (!body) { free(fields); return SPOOLMAN_FIELD_FAILED; }
#define FIELD_PUT(...) do { int w_ = snprintf(body + used, SPOOLMAN_FIELD_BODY_MAX - used, __VA_ARGS__); \
                            if (w_ < 0 || (size_t)w_ >= SPOOLMAN_FIELD_BODY_MAX - used) goto too_big; \
                            used += (size_t)w_; } while (0)
    if (!f) {
        FIELD_PUT("{\"name\":\"CC2 slot\",\"field_type\":\"choice\",\"multi_choice\":false,\"choices\":[");
        for (int k = 0; k < SPOOL_SLOTS; ++k) FIELD_PUT("%s\"%s\"", k ? "," : "", job->labels[k]);
        FIELD_PUT("]}");
        *added = SPOOL_SLOTS;
    } else {
        if (!spoolman_field_choices(f, f_end, job->labels, offered)) { result = SPOOLMAN_FIELD_TYPE; goto done; }
        for (int k = 0; k < SPOOL_SLOTS; ++k) if (!offered[k]) (*added)++;
        if (!*added) { result = SPOOLMAN_FIELD_ALREADY; goto done; }
        /* Its own texts as Spoolman sent them (already valid JSON), so nothing has to be escaped again. */
        const char *name = json_member(f, f_end, "name"), *name_end = name && *name == '"' ? json_string_end(name, f_end) : NULL;
        const char *order = json_member(f, f_end, "order"), *def = json_member(f, f_end, "default_value");
        const char *ce = NULL, *choices = json_member_object(f, f_end, "choices", '[', &ce);
        if (!name_end) { result = SPOOLMAN_FIELD_FAILED; goto done; }
        FIELD_PUT("{\"name\":%.*s,\"field_type\":\"choice\",\"multi_choice\":false", (int)(name_end - name), name);
        if (order && (*order == '-' || isdigit((unsigned char)*order))) {
            const char *o = order + 1; while (o < f_end && isdigit((unsigned char)*o)) ++o;
            FIELD_PUT(",\"order\":%.*s", (int)(o - order), order);
        }
        if (def && *def == '"') { const char *de = json_string_end(def, f_end); if (de) FIELD_PUT(",\"default_value\":%.*s", (int)(de - def), def); }
        const char *last = ce - 1;                                   /* the closing ']' of the choices */
        while (last > choices && isspace((unsigned char)last[-1])) --last;
        int empty = json_skip_space(choices + 1, ce) >= last;
        FIELD_PUT(",\"choices\":%.*s", (int)(last - choices), choices);
        for (int k = 0, first = empty; k < SPOOL_SLOTS; ++k)
            if (!offered[k]) { FIELD_PUT("%s\"%s\"", first ? "" : ",", job->labels[k]); first = 0; }
        FIELD_PUT("]}");
    }
#undef FIELD_PUT
    {
        char path[SPOOLMAN_PATH_MAX + SPOOLMAN_SLOT_KEY_MAX + 64], *reply = malloc(SPOOLMAN_BODY_MAX);
        snprintf(path, sizeof(path), "%s/api/v1/field/spool/%s", base, job->key);
        *http = reply ? spoolman_request(host, port, job->auth, "POST", path, body, reply, SPOOLMAN_BODY_MAX) : SPOOLMAN_E_NOSEND;
        result = *http == 200 ? (f ? SPOOLMAN_FIELD_UPDATED : SPOOLMAN_FIELD_CREATED)
               : *http >= 400 && *http < 500 ? SPOOLMAN_FIELD_REFUSED : SPOOLMAN_FIELD_FAILED;
        /* The answer is the new list of fields: it must now hold the field with every label. */
        if (result == SPOOLMAN_FIELD_UPDATED || result == SPOOLMAN_FIELD_CREATED) {
            const char *rl = json_skip_space(reply, reply + strlen(reply)), *rle = *rl == '[' ? json_container_end(rl, reply + strlen(reply)) : NULL;
            const char *nf = rle ? spoolman_field_find(rl, rle, job->key, &f_end) : NULL;
            int ok = nf && spoolman_field_choices(nf, f_end, job->labels, offered);
            for (int k = 0; ok && k < SPOOL_SLOTS; ++k) ok = offered[k];
            if (!ok) { result = SPOOLMAN_FIELD_REFUSED; }
        }
        free(reply);
    }
    goto done;
too_big:
    result = SPOOLMAN_FIELD_REFUSED; *http = 0;
done:
    free(body); free(fields);
    return result;
}

static void *spoolman_field_worker(void *arg) {
    spoolman_field_job job = *(spoolman_field_job *)arg;
    free(arg);
    char host[SPOOLMAN_HOST_MAX], base[SPOOLMAN_PATH_MAX]; int port, http = 0, added = 0, result;
    if (!spoolman_parse_url(job.url, host, sizeof(host), &port, base, sizeof(base))) result = SPOOLMAN_FIELD_FAILED;
    else result = spoolman_field_make(&job, host, port, base, &http, &added);
    pthread_mutex_lock(&spoolman_field_mutex);
    spoolman_field_result = result; spoolman_field_http = http > 0 ? http : 0; spoolman_field_added = added;
    spoolman_field_gen = job.gen; spoolman_field_busy = 0;
    pthread_mutex_unlock(&spoolman_field_mutex);
    if (result == SPOOLMAN_FIELD_CREATED || result == SPOOLMAN_FIELD_UPDATED || result == SPOOLMAN_FIELD_ALREADY)
        atomic_store(&spoolman_slot_kick, 1);
    return NULL;
}

/* POST /api/spoolman/slot-field: create the slot field in Spoolman, or add this printer's missing labels to it. 202 once
 * it runs (GET /api/spoolman, slot.create, says how it ended); a request while one runs joins it. */
static void spoolman_slot_field_response(int fd) {
    if (!spools_open(fd)) return;
    if (!spools.spoolman_enabled) { spools_fail_code(fd, 409, "spoolman_off", "Spoolman integration is disabled"); return; }
    if (!spools.spoolman_url[0]) { spools_fail_code(fd, 400, "spoolman_no_url", "Set the Spoolman server URL first"); return; }
    char host[SPOOLMAN_HOST_MAX], base[SPOOLMAN_PATH_MAX]; int port;
    if (!spoolman_parse_url(spools.spoolman_url, host, sizeof(host), &port, base, sizeof(base))) {
        spools_fail_code(fd, 400, "spoolman_bad_url", "Invalid Spoolman URL"); return;
    }
    pthread_mutex_lock(&spoolman_field_mutex);
    int running = spoolman_field_busy;
    if (!running) spoolman_field_busy = 1;
    pthread_mutex_unlock(&spoolman_field_mutex);
    if (!running) {
        spoolman_field_job *job = calloc(1, sizeof(*job));
        int started = 0;
        if (job) {
            snprintf(job->url, sizeof(job->url), "%s", spools.spoolman_url);
            snprintf(job->auth, sizeof(job->auth), "%s", spools.spoolman_basic_auth);
            snprintf(job->key, sizeof(job->key), "%s", spoolman_slot_key_of(&spools));
            spoolman_slot_labels_for(printer_name_get(), job->labels);
            job->gen = spoolman_generation();
            pthread_t thread;
            started = pthread_create(&thread, NULL, spoolman_field_worker, job) == 0;
            if (started) pthread_detach(thread); else free(job);
        }
        if (!started) {
            pthread_mutex_lock(&spoolman_field_mutex); spoolman_field_busy = 0; pthread_mutex_unlock(&spoolman_field_mutex);
            spools_fail_code(fd, 500, "spoolman_start_failed", "Cannot start the request"); return;
        }
    }
    spools_reply(fd, 202, "{\"ok\":true}\n");
}

/* Runs off the main thread. Only touches spoolman_outbox (its own mutex) and
 * the stack-local copy of what to send -- never `spools`. */
static void *spoolman_worker(void *arg) {
    spoolman_job_batch *batch = arg;
    char host[SPOOLMAN_HOST_MAX], base[SPOOLMAN_PATH_MAX];
    int port;
    spoolman_status_t cy; memset(&cy, 0, sizeof(cy));
    cy.epoch = batch->epoch; cy.reason = SPOOLMAN_R_OK;
    /* The slot field is read from every spool this cycle reads, only while it is to be written. */
    const int slot_writes = batch->slot_sync && !batch->slot_skip;
    spoolman_slot_parse_key = slot_writes ? batch->slot_key : NULL;
    spoolman_slot_parse_key2 = slot_writes && batch->slot_key2[0] ? batch->slot_key2 : NULL;
    if (!spoolman_parse_url(batch->url, host, sizeof(host), &port, base, sizeof(base))) {
        cy.reason = SPOOLMAN_R_BAD_URL;
        /* Nothing can be sent: the grams the tick already moved to in-flight go back to unsent, not into limbo. */
        for (int i = 0; i < batch->count; ++i) {
            if (batch->jobs[i].send <= 0) continue;
            spoolman_result r; memset(&r, 0, sizeof(r));
            snprintf(r.spool_id, sizeof(r.spool_id), "%s", batch->jobs[i].spool_id);
            snprintf(r.spoolman_id, sizeof(r.spoolman_id), "%s", batch->jobs[i].spoolman_id);
            r.epoch = batch->epoch; r.gen = batch->jobs[i].gen; r.outcome = SPOOLMAN_NOT_SENT;
            spoolman_stage(&r);
        }
    } else {
        const long long deadline = monotonic_ms() + spoolman_cycle_max_ms;
        int count = batch->count, start = 0, stopped = -1;
        /* Only for the slot field: the newest read of each linked spool in this cycle. */
        spoolman_spool *fresh = slot_writes && count ? calloc((size_t)count, sizeof(*fresh)) : NULL;
        char *have_fresh = slot_writes && count ? calloc((size_t)count, 1) : NULL;
        if (!have_fresh) { free(fresh); fresh = NULL; }
        pthread_mutex_lock(&spoolman_outbox_mutex);
        if (count > 0) start = spoolman_rotate % count;
        pthread_mutex_unlock(&spoolman_outbox_mutex);
        /* 1. Usage first: grams to send or to settle. A job the time ran out for gives its grams back as not
         *    sent (they were already moved to in-flight); an unsettled one simply waits for the next cycle. */
        for (int n = 0; n < count; ++n) {
            int i = (start + n) % count;
            if (!batch->jobs[i].send && !batch->jobs[i].reconcile) continue;
            if (monotonic_ms() >= deadline) {
                if (stopped < 0) stopped = i;
                if (batch->jobs[i].send > 0) {
                    spoolman_result r; memset(&r, 0, sizeof(r));
                    snprintf(r.spool_id, sizeof(r.spool_id), "%s", batch->jobs[i].spool_id);
                    snprintf(r.spoolman_id, sizeof(r.spoolman_id), "%s", batch->jobs[i].spoolman_id);
                    r.epoch = batch->epoch; r.gen = batch->jobs[i].gen; r.outcome = SPOOLMAN_NOT_SENT;
                    spoolman_stage(&r);
                }
                spoolman_note(&cy, SPOOLMAN_E_TIMEOUT);
                continue;
            }
            spoolman_run_job(batch, i, host, port, base, &cy, NULL, fresh ? &fresh[i] : NULL);
            if (fresh) have_fresh[i] = fresh[i].spoolman_id[0] != 0;
        }
        /* 2. The list: new spools to import, and the current state of the linked ones. */
        spoolman_spool *listed = batch->known_count ? malloc(sizeof(*listed) * (size_t)batch->known_count) : NULL;
        char found[SPOOLS_MAX]; memset(found, 0, sizeof(found));
        struct spoolman_slot_foreign *labelled = slot_writes ? calloc(SPOOLMAN_SLOT_FOREIGN_MAX, sizeof(*labelled)) : NULL;
        int labelled_count = 0, labelled_over = 0, listed_ok = 0;
        if (listed || !batch->known_count) {
            labelled_count = spoolman_list_pass(host, port, base, batch, deadline, &cy, listed, found, labelled, &labelled_over);
            listed_ok = cy.reason == SPOOLMAN_R_OK && labelled && !labelled_over;   /* the whole list was read, all of it kept */
        }
        /* 3. The linked spools that only want a refresh: from the list when they are in it, else one request each. */
        for (int n = 0; n < count; ++n) {
            int i = (start + n) % count;
            if (batch->jobs[i].send || batch->jobs[i].reconcile) continue;
            if (monotonic_ms() >= deadline) { if (stopped < 0) stopped = i; spoolman_note(&cy, SPOOLMAN_E_TIMEOUT); break; }
            int k = -1;
            for (int j = 0; j < batch->known_count; ++j)
                if (!strcmp(batch->known_ids[j], batch->jobs[i].spoolman_id)) { k = j; break; }
            spoolman_run_job(batch, i, host, port, base, &cy, k >= 0 && found[k] ? &listed[k] : NULL, fresh ? &fresh[i] : NULL);
            if (fresh) have_fresh[i] = fresh[i].spoolman_id[0] != 0;
        }
        /* 4. The slot field, from the newest read of each spool: the list (read after step 1), else the spool's own read. */
        if (slot_writes && count && !fresh) cy.slot_result = SPOOLMAN_SLOT_FAILED;   /* no memory to compare: next cycle */
        else if (batch->slot_sync) {
            for (int i = 0; i < count && fresh; ++i)
                for (int j = 0; j < batch->known_count; ++j)
                    if (found[j] && !strcmp(batch->known_ids[j], batch->jobs[i].spoolman_id)) { fresh[i] = listed[j]; have_fresh[i] = 1; break; }
            spoolman_slot_pass(batch, host, port, base, deadline, &cy, fresh, have_fresh, labelled, labelled_count,
                               listed_ok && stopped < 0 && monotonic_ms() < deadline);
        }
        free(listed); free(labelled); free(fresh); free(have_fresh);
        pthread_mutex_lock(&spoolman_outbox_mutex);
        spoolman_rotate = stopped >= 0 ? stopped : 0;
        pthread_mutex_unlock(&spoolman_outbox_mutex);
    }
    spoolman_slot_parse_key = spoolman_slot_parse_key2 = NULL;
    cy.time = (long long)spools_wall(NULL);
    spoolman_status_commit(&cy);
    pthread_mutex_lock(&spoolman_outbox_mutex);
    spoolman_worker_running = 0;
    pthread_mutex_unlock(&spoolman_outbox_mutex);
    free(batch);
    return NULL;
}

/* ---- the list of usage that was not sent: the user decides, nothing here runs by itself ---------------------- */

/* "Send selected": one /use per chosen entry, to the Spoolman spool the user chose for it, the same way the sync
 * sends (the used weight is read before, a lost answer is settled from the used weight after). An answer that stays
 * unclear leaves the entry on the list as "unsure": it is never sent a second time. */
typedef struct { unsigned id; char spoolman_id[SPOOLMAN_ID_MAX + 1]; double grams; } spoolman_send_job;
typedef struct {
    char url[SPOOLMAN_URL_MAX + 1], basic_auth[SPOOLMAN_AUTH_MAX + 1];
    unsigned epoch;
    int count;
    spoolman_send_job jobs[SPOOLMAN_HELD_MAX];
} spoolman_send_batch;
typedef struct { unsigned id, epoch; int outcome; } spoolman_send_result;   /* SENT, NOT_SENT, MISSING or DROP (= unsure) */

static spoolman_send_result spoolman_send_outbox[SPOOLMAN_HELD_MAX];   /* under spoolman_outbox_mutex */
static int spoolman_send_outbox_count;

static void spoolman_send_stage(unsigned id, unsigned epoch, int outcome) {
    pthread_mutex_lock(&spoolman_outbox_mutex);
    if (spoolman_send_outbox_count < SPOOLMAN_HELD_MAX)
        spoolman_send_outbox[spoolman_send_outbox_count++] = (spoolman_send_result){id, epoch, outcome};
    pthread_mutex_unlock(&spoolman_outbox_mutex);
}

static int spoolman_send_one(const char *host, int port, const char *base, const char *auth, const char *sid, double grams) {
    spoolman_spool before, after;
    int code = 0;
    if (!spoolman_get_spool_ex(host, port, base, auth, sid, &before, &code))
        return code == 404 && spoolman_list_answers(host, port, base, auth) ? SPOOLMAN_MISSING : SPOOLMAN_NOT_SENT;
    if (!before.have_used) return SPOOLMAN_NOT_SENT;
    char body[64], path[SPOOLMAN_PATH_MAX + 64], *reply = malloc(SPOOLMAN_BODY_MAX);
    snprintf(body, sizeof(body), "{\"use_weight\":%.3f}", grams);
    snprintf(path, sizeof(path), "%s/api/v1/spool/%s/use", base, sid);
    int status = reply ? spoolman_request(host, port, auth, "PUT", path, body, reply, SPOOLMAN_BODY_MAX) : SPOOLMAN_E_NOSEND;
    free(reply);
    if (status == 200) return SPOOLMAN_SENT;
    if (status == 404) return SPOOLMAN_MISSING;
    if (status == SPOOLMAN_E_NOSEND || (status >= 300 && status < 500)) return SPOOLMAN_NOT_SENT;
    /* 5xx, cut-off or unreadable reply: it may have been applied. Applied is certain when the used weight grew. */
    if (spoolman_get_spool(host, port, base, auth, sid, &after) && after.have_used &&
        after.used >= before.used + grams - SPOOLMAN_TOLERANCE_G) return SPOOLMAN_SENT;
    return SPOOLMAN_DROP;
}

static void *spoolman_send_worker(void *arg) {
    spoolman_send_batch *batch = arg;
    char host[SPOOLMAN_HOST_MAX], base[SPOOLMAN_PATH_MAX];
    int port, usable = spoolman_parse_url(batch->url, host, sizeof(host), &port, base, sizeof(base));
    const long long deadline = monotonic_ms() + spoolman_cycle_max_ms;
    for (int i = 0; i < batch->count; ++i) {
        const spoolman_send_job *job = &batch->jobs[i];
        int outcome = SPOOLMAN_NOT_SENT;                  /* no time left, or no usable address: nothing went out */
        if (usable && monotonic_ms() < deadline)
            outcome = spoolman_send_one(host, port, base, batch->basic_auth, job->spoolman_id, job->grams);
        spoolman_send_stage(job->id, batch->epoch, outcome);
    }
    pthread_mutex_lock(&spoolman_outbox_mutex);
    spoolman_worker_running = 0;
    pthread_mutex_unlock(&spoolman_outbox_mutex);
    free(batch);
    return NULL;
}

/* Main thread (spoolman_tick): what a send worker has found out goes into the list. */
static void spoolman_held_apply(const spoolman_send_result *results, int count) {
    for (int i = 0; i < count; ++i) {
        if (results[i].epoch != spoolman_epoch) continue;     /* the server settings changed since: those entries became "unsure" */
        int at = -1;
        for (int k = 0; k < spools.held_count; ++k) if (spools.held[k].id == results[i].id) at = k;
        if (at < 0 || !spools.held[at].sending) continue;
        spoolman_held_entry *h = &spools.held[at];
        h->sending = 0;
        if (results[i].outcome == SPOOLMAN_SENT) {
            memmove(h, h + 1, (size_t)(spools.held_count - at - 1) * sizeof(*h));
            spools.held_count--;
        } else if (results[i].outcome == SPOOLMAN_MISSING) h->reason = SPOOLMAN_HELD_NOT_FOUND;
        else if (results[i].outcome == SPOOLMAN_DROP) h->reason = SPOOLMAN_HELD_UNSURE;
        spools_touch(1);
    }
}

static spoolman_held_entry *spoolman_held_find(const char *text) {
    if (!text[0] || strlen(text) > 10) return NULL;
    for (const char *p = text; *p; ++p) if (!isdigit((unsigned char)*p)) return NULL;
    unsigned long id = strtoul(text, NULL, 10);
    for (int i = 0; i < spools.held_count; ++i) if (spools.held[i].id == id) return &spools.held[i];
    return NULL;
}

/* POST /api/spoolman/held/send: one line `<entry id>=<Spoolman spool id>` per chosen entry. Answers 202 when the
 * request has started; the page watches GET /api/spools (`spoolman_held`) for the result. */
static void spoolman_held_send_response(int fd, const char *body, size_t length) {
    spool_form f;
    if (!spool_form_parse(body, length, &f) || f.count < 2) { spools_fail(fd, 400, "Invalid request"); return; }
    if (!spools_open(fd)) return;
    if (!spools.spoolman_enabled || !spools.spoolman_url[0]) { spools_fail_code(fd, 409, "spoolman_off", "Spoolman sync is off"); return; }
    /* `gen` is the generation of the server settings the spools were chosen under (the page took it from the catalog it
     * chose from). A number of Spoolman means a spool only on the server it was read from: when the address or the login
     * changed since, the choice is refused, never read against the new server. */
    const char *gen = spool_form_get(&f, "gen");
    if (!gen || !gen[0] || strlen(gen) > 10) { spools_fail(fd, 400, "Invalid request"); return; }
    for (const char *p = gen; *p; ++p) if (!isdigit((unsigned char)*p)) { spools_fail(fd, 400, "Invalid request"); return; }
    if (strtoul(gen, NULL, 10) != (unsigned long)spoolman_generation()) {
        spools_fail_code(fd, 409, "spoolman_settings_changed", "The Spoolman server or login changed since the list was loaded: choose the spools again");
        return;
    }
    spoolman_send_batch *batch = calloc(1, sizeof(*batch));
    if (!batch) { spools_fail(fd, 500, "Out of memory"); return; }
    spoolman_held_entry *entries[SPOOLMAN_HELD_MAX];
    int n = 0;
    for (int i = 0; i < f.count; ++i) {
        if (!strcmp(f.key[i], "gen")) continue;
        spoolman_held_entry *h = spoolman_held_find(f.key[i]);
        const char *target = f.value[i];
        if (!h) { free(batch); spools_fail_code(fd, 404, "spoolman_held_unknown", "Unknown entry"); return; }
        /* "1" and "01" are two keys for one entry: the form only compares the texts, so the entry itself is checked. */
        for (int k = 0; k < n; ++k)
            if (entries[k] == h) { free(batch); spools_fail_code(fd, 400, "spoolman_held_twice", "The same entry twice in one request"); return; }
        if (!target[0] || strlen(target) > SPOOLMAN_ID_MAX || !spoolman_id_ok(target)) { free(batch); spools_fail_code(fd, 400, "spoolman_pick_spool", "Choose a Spoolman spool"); return; }
        if (h->reason == SPOOLMAN_HELD_UNSURE) { free(batch); spools_fail_code(fd, 409, "spoolman_held_unsure", "This amount may already be counted in Spoolman: it is never sent again"); return; }
        if (h->sending) { free(batch); spools_fail_code(fd, 409, "spoolman_held_sending", "This amount is being sent"); return; }
        entries[n] = h;
        batch->jobs[n].id = h->id; batch->jobs[n].grams = h->grams;
        snprintf(batch->jobs[n].spoolman_id, sizeof(batch->jobs[n].spoolman_id), "%s", target);
        n++;
    }
    if (!n) { free(batch); spools_fail(fd, 400, "Invalid request"); return; }
    batch->count = n;
    snprintf(batch->url, sizeof(batch->url), "%s", spools.spoolman_url);
    snprintf(batch->basic_auth, sizeof(batch->basic_auth), "%s", spools.spoolman_basic_auth);
    batch->epoch = spoolman_epoch;
    pthread_mutex_lock(&spoolman_outbox_mutex);
    int busy = spoolman_worker_running;
    pthread_mutex_unlock(&spoolman_outbox_mutex);
    if (busy) { free(batch); spools_fail_code(fd, 409, "spoolman_busy", "Spoolman sync is busy: try again in a moment"); return; }
    spool_store *before = spools_snapshot(fd);
    if (!before) { free(batch); return; }
    /* Written down before it is sent: if CC2 Control stops in the middle, the entry comes back as "unsure". */
    for (int i = 0; i < n; ++i) entries[i]->sending = 1;
    if (!spools_commit(fd, before)) { free(batch); return; }
    pthread_t thread;
    pthread_mutex_lock(&spoolman_outbox_mutex);
    int started = pthread_create(&thread, NULL, spoolman_send_worker, batch) == 0;
    if (started) { spoolman_worker_running = 1; pthread_detach(thread); }
    pthread_mutex_unlock(&spoolman_outbox_mutex);
    if (!started) {
        free(batch);
        for (int i = 0; i < n; ++i) entries[i]->sending = 0;     /* nothing went out */
        spools_touch(1); (void)spools_save();
        spools_fail_code(fd, 500, "spoolman_start_failed", "Cannot start the request");
        return;
    }
    spools_reply(fd, 202, "{\"ok\":true}\n");
}

/* POST /api/spoolman/held/discard (`id`): takes one entry off the list. Nothing is sent to Spoolman. */
static void spoolman_held_discard_response(int fd, const char *body, size_t length) {
    spool_form f;
    const char *id;
    if (!spool_form_parse(body, length, &f) || !(id = spool_form_get(&f, "id"))) { spools_fail(fd, 400, "Invalid request"); return; }
    if (!spools_open(fd)) return;
    spoolman_held_entry *h = spoolman_held_find(id);
    if (!h) { spools_fail_code(fd, 404, "spoolman_held_unknown", "Unknown entry"); return; }
    if (h->sending) { spools_fail_code(fd, 409, "spoolman_held_sending", "This amount is being sent"); return; }
    spool_store *before = spools_snapshot(fd);
    if (!before) return;
    h = spoolman_held_find(id);
    int at = (int)(h - spools.held);
    memmove(h, h + 1, (size_t)(spools.held_count - at - 1) * sizeof(*h));
    spools.held_count--;
    if (spools_commit(fd, before)) spools_reply(fd, 200, "{\"ok\":true}\n");
}

/* POST /api/spoolman/unlink-old: after an address change, takes the spools that were linked then off the numbers of
 * the old server. The spools stay; amounts they still had pending go on the list. Spools imported from the new server
 * since, and links the user set by hand, are not touched. */
static void spoolman_unlink_old_response(int fd) {
    if (!spools_open(fd)) return;
    if (!spoolman_stale_count()) { spools_fail_code(fd, 409, "spoolman_no_old", "There are no old connections"); return; }
    spool_store *before = spools_snapshot(fd);
    if (!before) return;
    int full = 0;
    for (int i = 0; i < spools.count; ++i) {
        spool_entry *sp = &spools.spools[i];
        if (!sp->spoolman_id[0] || !sp->spoolman_stale) continue;
        if (!spoolman_hold(sp, sp->spoolman_unsent, SPOOLMAN_HELD_SERVER) ||
            !spoolman_hold(sp, sp->spoolman_inflight, SPOOLMAN_HELD_UNSURE)) full = 1;
        sp->spoolman_id[0] = 0;
        sp->spoolman_unsent = sp->spoolman_inflight = 0;
        sp->spoolman_base = -1;
        sp->spoolman_gen++;
        sp->spoolman_miss = 0;
        sp->spoolman_absent_cycle = sp->spoolman_auto_archived = 0;
        sp->spoolman_stale = 0;
    }
    if (full) {
        spools = *before; free(before);
        spools_fail_code(fd, 409, "spoolman_held_full", "The list of unsent usage is full: review it first");
        return;
    }
    if (spools_commit(fd, before)) spools_reply(fd, 200, "{\"ok\":true}\n");
}

/* POST /api/spoolman/keep-old: after an address change, the user says it is the same server: the spools keep their
 * numbers, the sync takes over what Spoolman says again and sends what was collected meanwhile. Nothing else changes. */
static void spoolman_keep_old_response(int fd) {
    if (!spools_open(fd)) return;
    if (!spoolman_stale_count()) { spools_fail_code(fd, 409, "spoolman_no_old", "There are no old connections"); return; }
    spool_store *before = spools_snapshot(fd);
    if (!before) return;
    for (int i = 0; i < spools.count; ++i) spools.spools[i].spoolman_stale = 0;
    if (spools_commit(fd, before)) spools_reply(fd, 200, "{\"ok\":true}\n");
}

/* The worker may have started before a load or a charge. Recheck local ownership here, on
 * the main thread. Keep the link, usage and history, and never undo a manual archive. */
static int spoolman_reconcile_inventory(spool_entry *sp, const spoolman_result *r) {
    unsigned previous = sp->spoolman_absent_cycle;
    sp->spoolman_absent_cycle = 0;
    if (!spools.spoolman_enabled || sp->spoolman_stale || !sp->spoolman_id[0]) return 0;
    if (r->have_pull && !r->spool.archived && sp->spoolman_auto_archived) {
        sp->archived = sp->spoolman_auto_archived = 0;
        return 1;
    }
    if (!r->inventory_missing || sp->archived || sp->spoolman_unsent > 0 || sp->spoolman_inflight > 0) return 0;
    for (int i = 0; i < SPOOL_SLOTS; ++i)
        if (!strcmp(spools.slots[i].spool, sp->id)) return 0;
    for (int i = 0; i < spools.held_count; ++i)
        if (!strcmp(spools.held[i].spool, sp->id) || !strcmp(spools.held[i].spoolman_id, sp->spoolman_id)) return 0;
    if (!previous || previous + 1 != spoolman_inventory_cycle) {
        sp->spoolman_absent_cycle = spoolman_inventory_cycle;
        return 0;
    }
    sp->archived = sp->spoolman_auto_archived = 1;
    return 1;
}

/* Called from spools_tick(). Drains any results the worker has staged, then
 * -- at most once per SPOOLMAN_TICK_MS, and only if no worker is already
 * running -- starts a new one for every spool that is linked (spoolman_id
 * set) and either has unsent usage or is simply due a refresh. */
static int spoolman_tick_ex(long long now, int force) {
    atomic_store(&spoolman_paused, !spools.spoolman_enabled);
    atomic_store(&spoolman_live_epoch, spoolman_epoch);
    pthread_mutex_lock(&spoolman_outbox_mutex);
    /* Taken out of the outbox only once copied: without the memory for it the results wait there for the next tick. */
    const int waiting = spoolman_outbox_count;
    spoolman_result *drained = waiting ? malloc((size_t)waiting * sizeof(*drained)) : NULL;
    const int count = drained ? waiting : 0;
    if (drained) { memcpy(drained, spoolman_outbox, (size_t)count * sizeof(*drained)); spoolman_outbox_count = 0; }
    spoolman_send_result sent[SPOOLMAN_HELD_MAX];
    int sent_count = spoolman_send_outbox_count;
    memcpy(sent, spoolman_send_outbox, (size_t)sent_count * sizeof(sent[0]));
    spoolman_send_outbox_count = 0;
    int running = spoolman_worker_running;
    struct { unsigned epoch; spoolman_slot_identity id; } retire[SPOOLMAN_SLOT_RETIRED_MAX];
    int retire_count = spoolman_retire_done_count;
    memcpy(retire, spoolman_retire_done, sizeof(retire[0]) * (size_t)retire_count);
    spoolman_retire_done_count = 0;
    pthread_mutex_unlock(&spoolman_outbox_mutex);
    if (sent_count) spoolman_held_apply(sent, sent_count);
    /* Earlier key/name pairs with nothing left: off the list. */
    for (int r = 0; r < retire_count; ++r) {
        if (retire[r].epoch != spoolman_epoch) continue;
        for (int i = 0; i < spools.slot_retired_count; ++i)
            if (!strcmp(spools.slot_retired[i].key, retire[r].id.key) && !strcmp(spools.slot_retired[i].name, retire[r].id.name)) {
                memmove(&spools.slot_retired[i], &spools.slot_retired[i + 1], sizeof(spools.slot_retired[0]) * (size_t)(spools.slot_retired_count - i - 1));
                spools.slot_retired_count--;
                spools_touch(1);
                break;
            }
    }
    if (atomic_load(&spoolman_slot_kick) && !running && spools.spoolman_enabled && spools.spoolman_url[0]) {
        atomic_store(&spoolman_slot_kick, 0);
        force = 1;
    }

    for (int i = 0; i < count; ++i) {
        const spoolman_result *r = &drained[i];
        if (r->epoch != spoolman_epoch) continue;        /* the server settings changed since the request began */
        if (r->is_new) {
            if (!spools.spoolman_enabled) continue;
            if (spool_find_by_spoolman_id(r->spoolman_id) || spools.count >= SPOOLS_MAX) continue;
            /* Built off to the side, then copied in -- spools_new_id() checks the array
             * for a free id, so the slot must not already "contain itself" while empty. */
            spool_entry s; memset(&s, 0, sizeof(s));
            spools_new_id(s.id);
            snprintf(s.spoolman_id, sizeof(s.spoolman_id), "%s", r->spoolman_id);
            snprintf(s.material, sizeof(s.material), "%s", r->spool.material[0] ? r->spool.material : "PLA");
            snprintf(s.name, sizeof(s.name), "%s", r->spool.name);
            snprintf(s.brand, sizeof(s.brand), "%s", r->spool.brand);   /* "" -> the tray says Generic */
            s.tare = r->spool.tare;
            snprintf(s.color, sizeof(s.color), "%s", r->spool.color[0] ? r->spool.color : "#808080");
            s.diameter = 1.75;
            s.density = r->spool.density > 0 ? r->spool.density : SPOOL_DENSITY;
            s.net = r->spool.net > 0 ? r->spool.net : (r->spool.remaining >= 1 ? r->spool.remaining : 1000);
            s.remaining = r->spool.remaining;
            s.spoolman_base = -1;
            s.created = (long long)spools_wall(NULL);
            spools.spools[spools.count++] = s;
            spools_log('n', s.id, -1, s.remaining, 0, "", NULL, "");
            spools_touch(1);
            continue;
        }
        spool_entry *sp = spool_find(r->spool_id);
        /* Unlinked, relinked to another Spoolman spool or deleted meanwhile: this answer is for something else. */
        if (!sp || sp->spoolman_gen != r->gen || strcmp(sp->spoolman_id, r->spoolman_id)) continue;
        /* One 404 is not believed (a proxy that hiccups): only the second one in the next sync cycle says the spool
         * is gone. It counts only while Spoolman's list answers in that cycle: a wrong base path says 404 for every
         * spool. Any other answer, a failure included, starts the count again. */
        int gone = 0;
        if (r->missing && r->api_ok) gone = ++sp->spoolman_miss >= 2;
        else sp->spoolman_miss = 0;
        switch (r->outcome) {
        case SPOOLMAN_SENT: case SPOOLMAN_APPLIED:
            sp->spoolman_inflight = 0; sp->spoolman_base = -1; break;
        case SPOOLMAN_DROP:
            /* Not sent again, and not forgotten: the user sees it as "unsure" (a full list forgets it, as before). */
            (void)spoolman_hold(sp, sp->spoolman_inflight, SPOOLMAN_HELD_UNSURE);
            sp->spoolman_inflight = 0; sp->spoolman_base = -1; break;
        case SPOOLMAN_MISSING:
            if (!gone) {
                /* The first 404: nothing was sent, so new grams go back to unsent; grams of an earlier request
                 * stay in flight and are settled by the next cycle. */
                if (!r->settle) { sp->spoolman_unsent += sp->spoolman_inflight; sp->spoolman_inflight = 0; sp->spoolman_base = -1; }
                break;
            }
            /* Spoolman has no such spool: the grams wait on the list instead of being tried again every cycle. */
            if (!spoolman_hold(sp, sp->spoolman_inflight, SPOOLMAN_HELD_NOT_FOUND)) sp->spoolman_unsent += sp->spoolman_inflight;
            sp->spoolman_inflight = 0; sp->spoolman_base = -1; break;
        case SPOOLMAN_NOT_SENT: case SPOOLMAN_REQUEUE:
            sp->spoolman_unsent += sp->spoolman_inflight; sp->spoolman_inflight = 0; sp->spoolman_base = -1; break;
        case SPOOLMAN_AMBIGUOUS:
            sp->spoolman_base = r->base; break;
        default: break;
        }
        /* A spool still connected to the number of an old server (the address changed and nobody has said yet whether
         * it is the same server): Spoolman's spool of that number may be another one, so nothing of it is taken over. */
        if (r->have_pull && spools.spoolman_enabled && !sp->spoolman_stale) {
            const spoolman_spool *p = &r->spool;
            if (p->material[0]) snprintf(sp->material, sizeof(sp->material), "%s", p->material);
            if (p->name[0]) snprintf(sp->name, sizeof(sp->name), "%s", p->name);
            if (p->brand[0]) snprintf(sp->brand, sizeof(sp->brand), "%s", p->brand);
            if (p->color[0]) snprintf(sp->color, sizeof(sp->color), "%s", p->color);
            if (p->have_nominal) sp->net = p->net;
            /* Spoolman's figure, less what it has not been told about: usage charged while the request was out,
             * and grams still in flight. Never the bare reply, which would undo them. A spool Spoolman has no
             * weight for (neither the spool nor its filament has a start weight) keeps the weight it has here. */
            if (p->have_remaining) {
                sp->remaining = p->remaining - sp->spoolman_unsent - sp->spoolman_inflight;
                if (sp->remaining < -1e6) sp->remaining = -1e6;
            }
        }
        int inventory_changed = spoolman_reconcile_inventory(sp, r);
        spools_touch(inventory_changed || r->outcome != SPOOLMAN_NONE);
    }
    free(drained);

    /* No new cycle while results of the last one still wait: it would be built on the accounting they have not changed yet. */
    if (count < waiting || running || !spools.spoolman_enabled || !spools.spoolman_url[0] || (!force && now - spoolman_last_tick_ms < SPOOLMAN_TICK_MS)) return 0;
    spoolman_job_batch *batch = malloc(sizeof(*batch));
    if (!batch) return -1;
    memset(batch, 0, sizeof(*batch));
    snprintf(batch->url, sizeof(batch->url), "%s", spools.spoolman_url);
    snprintf(batch->basic_auth, sizeof(batch->basic_auth), "%s", spools.spoolman_basic_auth);
    batch->epoch = spoolman_epoch;
    batch->free_slots = SPOOLS_MAX - spools.count;
    int moved = 0;
    /* While old connections wait for the user's decision, nothing is sent: the Spoolman spool of a number may be
     * another one on the new server. New usage is only collected (it stays unsent) and is dealt with after the choice. */
    const int hold_sending = spoolman_stale_count() > 0;
    /* The slot field: only from what the printer follows (tracking on), and not while the old connections wait. */
    batch->slot_sync = spools.spoolman_slot_sync;
    batch->slot_skip = !spools.enabled ? SPOOLMAN_SLOT_TRACKING_OFF : hold_sending ? SPOOLMAN_SLOT_WAITING : 0;
    snprintf(batch->slot_key, sizeof(batch->slot_key), "%s", spoolman_slot_key_of(&spools));
    snprintf(batch->slot_name, sizeof(batch->slot_name), "%s", printer_name_get());
    spoolman_slot_labels_for(batch->slot_name, batch->slot_labels);
    /* Earlier pairs only while the field is written this cycle: otherwise spoolman_slot_pass() returns at once, nothing
     * would retire them, and they would only make every cycle read the whole list (spoolman_pass_spool). They wait. */
    for (int i = 0; !batch->slot_skip && batch->slot_sync && i < spools.slot_retired_count &&
                    batch->retired_count < SPOOLMAN_SLOT_RETIRED_MAX; ++i) {
        const spoolman_slot_identity *r = &spools.slot_retired[i];
        if (!strcmp(r->key, batch->slot_key) && !strcmp(r->name, batch->slot_name)) continue;   /* the pair in use again */
        snprintf(batch->retired[batch->retired_count].key, sizeof(batch->retired[0].key), "%s", r->key);
        snprintf(batch->retired[batch->retired_count].name, sizeof(batch->retired[0].name), "%s", r->name);
        spoolman_slot_labels_for(r->name, batch->retired[batch->retired_count].labels);
        if (!batch->slot_key2[0] && strcmp(r->key, batch->slot_key)) snprintf(batch->slot_key2, sizeof(batch->slot_key2), "%s", r->key);
        batch->retired_count++;
    }
    for (int i = 0; i < spools.count && batch->count < SPOOLS_MAX; ++i) {
        spool_entry *sp = &spools.spools[i];
        if (!sp->spoolman_id[0]) continue;
        if (batch->known_count < SPOOLS_MAX)
            snprintf(batch->known_ids[batch->known_count++], SPOOLMAN_ID_MAX + 1, "%s", sp->spoolman_id);
        int job = batch->count;
        if (sp->spoolman_inflight > 0) {
            batch->jobs[job].reconcile = 1;
            batch->jobs[job].inflight = sp->spoolman_inflight;
            batch->jobs[job].base = sp->spoolman_base;
        } else if (sp->spoolman_unsent > 0 && !hold_sending) {
            /* Written down before it is sent: if CC2 stops in the middle, the grams are in flight, not unsent,
             * and are never sent twice. */
            sp->spoolman_inflight = sp->spoolman_unsent;
            sp->spoolman_unsent = 0;
            sp->spoolman_base = -1;
            batch->jobs[job].send = sp->spoolman_inflight;
            moved = 1;
        }
        batch->jobs[job].gen = sp->spoolman_gen;
        batch->jobs[job].slot = -1;
        for (int k = 0; k < SPOOL_SLOTS; ++k)
            if (!strcmp(spools.slots[k].spool, sp->id)) { batch->jobs[job].slot = k; break; }
        snprintf(batch->jobs[job].spool_id, sizeof(batch->jobs[job].spool_id), "%s", sp->id);
        snprintf(batch->jobs[job].spoolman_id, sizeof(batch->jobs[job].spoolman_id), "%s", sp->spoolman_id);
        batch->count++;
    }
    if (moved) { spools_touch(1); (void)spools_save(); }
    pthread_t thread;
    pthread_mutex_lock(&spoolman_outbox_mutex);
    if (!++spoolman_inventory_cycle) ++spoolman_inventory_cycle;
    int started = pthread_create(&thread, NULL, spoolman_worker, batch) == 0;
    if (started) { spoolman_worker_running = 1; pthread_detach(thread); }
    else {
        free(batch);
        /* Nothing went out: put the grams back where they were. */
        for (int i = 0; i < spools.count; ++i) {
            spool_entry *sp = &spools.spools[i];
            if (sp->spoolman_id[0] && sp->spoolman_inflight > 0 && sp->spoolman_base < 0) {
                sp->spoolman_unsent += sp->spoolman_inflight; sp->spoolman_inflight = 0;
            }
        }
    }
    pthread_mutex_unlock(&spoolman_outbox_mutex);
    spoolman_last_tick_ms = now;
    return started ? 1 : -1;
}

static void spoolman_tick(long long now) { (void)spoolman_tick_ex(now, 0); }

/* A completed worker can still have results waiting for the main-thread import/accounting. */
static int spoolman_busy(void) {
    pthread_mutex_lock(&spoolman_outbox_mutex);
    int busy = spoolman_worker_running || spoolman_outbox_count || spoolman_send_outbox_count;
    pthread_mutex_unlock(&spoolman_outbox_mutex);
    return busy;
}

/* POST /api/spoolman/sync: the normal cycle now, using saved settings, never a parallel worker.
 * Main-thread handler like the periodic tick. Held/unsure entries keep their existing guards. */
static void spoolman_sync_response(int fd) {
    if (!spools_open(fd)) return;
    if (!spools.spoolman_enabled) { spools_fail_code(fd, 409, "spoolman_off", "Spoolman integration is disabled"); return; }
    if (!spools.spoolman_url[0]) { spools_fail_code(fd, 400, "spoolman_no_url", "Set the Spoolman server URL first"); return; }
    char host[SPOOLMAN_HOST_MAX], base[SPOOLMAN_PATH_MAX]; int port;
    if (!spoolman_parse_url(spools.spoolman_url, host, sizeof(host), &port, base, sizeof(base))) {
        spools_fail_code(fd, 400, "spoolman_bad_url", "Invalid Spoolman URL"); return;
    }
    if (!spoolman_busy() && spoolman_tick_ex(monotonic_ms(), 1) < 0) {
        spools_fail_code(fd, 500, "spoolman_start_failed", "Cannot start the request"); return;
    }
    spools_reply(fd, 202, "{\"ok\":true}\n");
}

/* The same host, port and base path: how the address is written does not matter. Anything that is not a usable address
 * is never "the same". */
static int spoolman_same_server(const char *a, const char *b) {
    char host_a[SPOOLMAN_HOST_MAX], base_a[SPOOLMAN_PATH_MAX], host_b[SPOOLMAN_HOST_MAX], base_b[SPOOLMAN_PATH_MAX];
    int port_a, port_b;
    if (!spoolman_parse_url(a, host_a, sizeof(host_a), &port_a, base_a, sizeof(base_a)) ||
        !spoolman_parse_url(b, host_b, sizeof(host_b), &port_b, base_b, sizeof(base_b))) return 0;
    struct in_addr x, y;
    if (inet_pton(AF_INET, host_a, &x) != 1 || inet_pton(AF_INET, host_b, &y) != 1) return 0;
    return x.s_addr == y.s_addr && port_a == port_b && !strcmp(base_a, base_b);
}

/* ---- HTTP: POST /api/spoolman {url, basic_auth} (empty url turns sync off) ---- */
static void spoolman_config_response(int fd, const char *body, size_t length) {
    spool_form f;
    if (!spool_form_parse(body, length, &f)) { spools_fail(fd, 400, "Invalid request"); return; }
    if (!spools_open(fd)) return;
    const char *url = spool_form_get(&f, "url"), *auth = spool_form_get(&f, "basic_auth");
    const char *enabled = spool_form_get(&f, "enabled");
    if (enabled && strcmp(enabled, "0") && strcmp(enabled, "1")) { spools_fail_code(fd, 400, "spoolman_bad_flag", "Invalid enabled flag"); return; }
    const char *slot_sync = spool_form_get(&f, "slot_sync"), *slot_key = spool_form_get(&f, "slot_key");
    if (slot_sync && strcmp(slot_sync, "0") && strcmp(slot_sync, "1")) { spools_fail_code(fd, 400, "spoolman_bad_flag", "Invalid slot_sync flag"); return; }
    if (slot_key && slot_key[0] && !spoolman_slot_key_ok(slot_key)) {
        spools_fail_code(fd, 400, "spoolman_bad_slot_key", "Invalid Spoolman field key: 1 to 64 lowercase letters, digits or _"); return;
    }
    if (url && url[0]) {
        char host[SPOOLMAN_HOST_MAX], base[SPOOLMAN_PATH_MAX];
        int port;
        if (strlen(url) > SPOOLMAN_URL_MAX || !spoolman_parse_url(url, host, sizeof(host), &port, base, sizeof(base))) {
            spools_fail_code(fd, 400, "spoolman_bad_url", "Invalid URL: use http://IPv4-address[:port][/path] (host names are not resolved, no TLS)"); return;
        }
    } else if (url && !url[0]) {
        /* turning sync off: fine, nothing to validate */
    }
    if (auth && strlen(auth) > SPOOLMAN_AUTH_MAX) { spools_fail_code(fd, 400, "spoolman_auth_too_long", "basic_auth is too long"); return; }
    spool_store *before = spools_snapshot(fd);
    if (!before) return;
    /* Another server, not another way of writing the same one (a slash at the end, the default port spelled out). */
    int url_changed = url && strcmp(url, spools.spoolman_url) && !spoolman_same_server(url, spools.spoolman_url);
    int changed = url_changed || (auth && strcmp(auth, spools.spoolman_basic_auth));
    int toggled = enabled && spools.spoolman_enabled != (enabled[0] == '1');
    if (enabled) spools.spoolman_enabled = enabled[0] == '1';
    if (toggled || changed)
        for (int i = 0; i < spools.count; ++i) spools.spools[i].spoolman_absent_cycle = 0;
    /* The slot field settings are not a change of server: no new generation, nothing goes on the list. */
    const char *slot_key_now = slot_key ? (slot_key[0] ? slot_key : SPOOLMAN_SLOT_KEY_DEFAULT) : spoolman_slot_key_of(&spools);
    int slot_changed = (slot_sync && spools.spoolman_slot_sync != (slot_sync[0] == '1')) || strcmp(slot_key_now, spoolman_slot_key_of(&spools));
    /* A new key: what this printer wrote under the old one is removed by the next cycles. */
    if (strcmp(slot_key_now, spoolman_slot_key_of(&spools))) spoolman_slot_identity_changed(spoolman_slot_key_of(&spools), printer_name_get());
    if (slot_sync) spools.spoolman_slot_sync = slot_sync[0] == '1';
    if (spools.spoolman_slot_sync) spools.spoolman_slot_used = 1;
    if (slot_key) snprintf(spools.spoolman_slot_key, sizeof(spools.spoolman_slot_key), "%s", slot_key);
    if (url) snprintf(spools.spoolman_url, sizeof(spools.spoolman_url), "%s", url);
    if (auth) snprintf(spools.spoolman_basic_auth, sizeof(spools.spoolman_basic_auth), "%s", auth);
    if (changed) {
        /* A different server (or login): requests still running for the old one are discarded when they answer.
         * What was pending is not thrown away and not sent on its own: it goes on the list of unsent usage, where
         * the user decides. Turning the sync off (an empty address) is the user's own decision and clears it. */
        int turned_off = url && !url[0], full = 0;
        /* An entry from an earlier change of the login says "the spool is the same". After a change of the server that
         * is no longer true: its number is a number of the old server, so it is told like any other old number. */
        if (url_changed)
            for (int i = 0; i < spools.held_count; ++i)
                if (spools.held[i].reason == SPOOLMAN_HELD_LOGIN) spools.held[i].reason = SPOOLMAN_HELD_SERVER;
        for (int i = 0; i < spools.count; ++i) {
            spool_entry *sp = &spools.spools[i];
            if (!sp->spoolman_id[0] || turned_off) continue;
            if (!spoolman_hold(sp, sp->spoolman_unsent, url_changed ? SPOOLMAN_HELD_SERVER : SPOOLMAN_HELD_LOGIN) ||
                !spoolman_hold(sp, sp->spoolman_inflight, SPOOLMAN_HELD_UNSURE)) full = 1;
        }
        if (full) {
            spools = *before; free(before);
            spools_fail_code(fd, 409, "spoolman_held_full", "The list of unsent usage is full: review it first");
            return;
        }
        /* A request for the list's own entries may have reached the old server: it is not sent again. */
        for (int i = 0; i < spools.held_count; ++i)
            if (spools.held[i].sending) { spools.held[i].sending = 0; spools.held[i].reason = SPOOLMAN_HELD_UNSURE; }
        spoolman_epoch++;
        for (int i = 0; i < spools.count; ++i) {
            spools.spools[i].spoolman_unsent = spools.spools[i].spoolman_inflight = 0;
            spools.spools[i].spoolman_base = -1;
            spools.spools[i].spoolman_miss = 0;
            /* Every spool that is linked now is linked to a number of the old server; one imported later is not. */
            if (url_changed) {
                spools.spools[i].spoolman_auto_archived = 0;
                spools.spools[i].spoolman_stale = !turned_off && spools.spools[i].spoolman_id[0];
            }
        }
    }
    if (spools_commit(fd, before)) {
        atomic_store(&spoolman_paused, !spools.spoolman_enabled);
        atomic_store(&spoolman_live_epoch, spoolman_epoch);
        /* A new address or login is looked at at once, not up to two minutes later (the status page says "not synchronised yet" until then). */
        if ((toggled || changed || (slot_changed && spools.spoolman_slot_sync)) && spools.spoolman_enabled)
            spoolman_last_tick_ms = -SPOOLMAN_TICK_MS; /* the clock is the uptime: 0 would wait for the first two minutes */
        spools_reply(fd, 200, "{\"ok\":true}\n");
    }
}

/* ---- GET /api/spoolman: what the last sync cycle did ---------------------------------------------------- */

static void spoolman_status_response(int fd) {
    if (!spools_open(fd)) return;
    pthread_mutex_lock(&spoolman_status_mutex);
    spoolman_status_t st = spoolman_status;
    pthread_mutex_unlock(&spoolman_status_mutex);
    if (st.epoch != spoolman_epoch) memset(&st, 0, sizeof(st));   /* a cycle for another server says nothing about this one */
    int unsent = 0, inflight = 0;
    double grams = 0, held_grams = 0;
    for (int i = 0; i < spools.held_count; ++i) held_grams += spools.held[i].grams;
    for (int i = 0; i < spools.count; ++i) {
        const spool_entry *sp = &spools.spools[i];
        if (!sp->spoolman_id[0]) continue;
        if (sp->spoolman_unsent > 0) { unsent++; grams += sp->spoolman_unsent; }
        if (sp->spoolman_inflight > 0) inflight++;
    }
    char text[3584];
    int n = snprintf(text, sizeof(text),
        "{\"busy\":%s,\"enabled\":%s,\"configured\":%s,\"last_sync\":%lld,\"result\":\"%s\",\"http\":%d,"
        "\"unsent_spools\":%d,\"unsent_grams\":%.2f,\"inflight_spools\":%d,\"held_entries\":%d,\"held_grams\":%.2f,"
        "\"list\":{\"pages\":%d,\"read\":%d,\"new\":%d,\"unreadable\":%d,\"no_weight\":%d,\"library_full\":%d,"
        "\"too_large\":%d,\"no_material\":%d,\"no_colour\":%d},\"archived_linked\":%d,\"linked_no_weight\":%d,\"orphaned\":[",
        spoolman_busy() ? "true" : "false", spools.spoolman_enabled ? "true" : "false", spools.spoolman_url[0] ? "true" : "false", st.time,
        spoolman_reason_name[st.reason], st.http, unsent, grams, inflight, spools.held_count, held_grams, st.pages, st.read, st.offered,
        st.unreadable, st.no_weight, st.library_full, st.too_large, st.no_material, st.no_colour, st.archived_linked,
        st.linked_no_weight);
    for (int i = 0; i < st.orphans && i < SPOOLMAN_ORPHAN_MAX && n > 0 && (size_t)n < sizeof(text) - 64; ++i)
        n += snprintf(text + n, sizeof(text) - (size_t)n, "%s\"%s\"", i ? "," : "", st.orphan_ids[i]);
    /* The slot field: "off" while the setting is off, "never" until a cycle ran with it on. The key and the choice are
     * plain ASCII (spoolman_slot_key_ok, the labels): nothing to escape. */
    int slot_result = !spools.spoolman_slot_sync ? SPOOLMAN_SLOT_OFF : st.slot_result == SPOOLMAN_SLOT_OFF ? SPOOLMAN_SLOT_NEVER : st.slot_result;
    spoolman_slot_label_set labels;
    spoolman_slot_labels_for(printer_name_get(), labels);
    pthread_mutex_lock(&spoolman_field_mutex);
    int field_busy = spoolman_field_busy, field_mine = spoolman_field_gen == spoolman_generation();
    int field_result = field_mine ? spoolman_field_result : SPOOLMAN_FIELD_NONE, field_http = field_mine ? spoolman_field_http : 0;
    int field_added = field_mine ? spoolman_field_added : 0;
    pthread_mutex_unlock(&spoolman_field_mutex);
    if (n > 0 && (size_t)n < sizeof(text))
        n += snprintf(text + n, sizeof(text) - (size_t)n,
            "],\"orphaned_count\":%d,\"slot\":{\"enabled\":%s,\"key\":\"%s\",\"name\":\"%s\",\"labels\":[\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"],"
            "\"result\":\"%s\",\"http\":%d,\"choice\":\"%s\",\"written\":%d,\"cleared\":%d,\"pending\":%d,\"retired\":%d,"
            "\"create\":{\"busy\":%s,\"result\":\"%s\",\"http\":%d,\"added\":%d}}}\n",
            st.orphans, spools.spoolman_slot_sync ? "true" : "false", spoolman_slot_key_of(&spools), printer_name_get(),
            labels[0], labels[1], labels[2], labels[3], labels[4],
            spoolman_slot_result_name[slot_result], slot_result == SPOOLMAN_SLOT_OFF ? 0 : st.slot_http,
            slot_result == SPOOLMAN_SLOT_CHOICE_MISSING ? st.slot_choice : "", st.slot_written, st.slot_cleared, st.slot_pending,
            spools.slot_retired_count, field_busy ? "true" : "false", spoolman_field_result_name[field_result], field_http, field_added);
    respond(fd, 200, "OK", "application/json; charset=utf-8", text, strlen(text));
}

/* ---- Spoolman catalog: the browser's own picker, instead of typing an id blind ------------- */

typedef struct { spoolman_spool *list; int count, truncated; } spoolman_catalog_fill;
typedef struct {
    char url[SPOOLMAN_URL_MAX + 1], auth[SPOOLMAN_AUTH_MAX + 1];
    unsigned gen, serial;     /* the generation of the server settings it reads under, and the number of the read */
} spoolman_catalog_job;

static int spoolman_catalog_spool(const spoolman_spool *e, void *ctx) {
    spoolman_catalog_fill *fill = ctx;
    if (fill->count >= SPOOLMAN_CATALOG_MAX) { fill->truncated = 1; return 1; }
    fill->list[fill->count++] = *e;
    return 0;
}

/* The same pages the sync reads (see spoolman_read_pages), so a large library is no problem here either. */
static void *spoolman_catalog_worker(void *arg) {
    spoolman_catalog_job job = *(spoolman_catalog_job *)arg;
    free(arg);
    const char *url = job.url, *auth = job.auth;
    char host[SPOOLMAN_HOST_MAX], base[SPOOLMAN_PATH_MAX]; int port;
    const char *error = NULL;
    spoolman_catalog_fill fill = {malloc(sizeof(spoolman_spool) * SPOOLMAN_CATALOG_MAX), 0, 0};
    if (!fill.list) error = "Out of memory";
    else if (!spoolman_parse_url(url, host, sizeof(host), &port, base, sizeof(base))) error = "Invalid URL";
    else {
        spoolman_status_t cy; memset(&cy, 0, sizeof(cy));
        cy.reason = SPOOLMAN_R_OK;
        spoolman_read_pages(host, port, base, auth, monotonic_ms() + spoolman_cycle_max_ms, &cy, spoolman_catalog_spool, &fill);
        if (cy.reason != SPOOLMAN_R_OK) error = spoolman_reason_text(cy.reason);
    }
    pthread_mutex_lock(&spoolman_catalog_mutex);
    /* Only the latest read counts. One that was started for an earlier server (or overtaken by a newer read) ends here
     * without touching the list or the flag; a page asking for the new server never gets the old one's spools. */
    if (job.serial == spoolman_catalog_serial) {
        if (!spoolman_catalog_valid || spoolman_catalog_gen != job.gen) { spoolman_catalog_count = 0; spoolman_catalog_truncated = 0; }
        if (error) snprintf(spoolman_catalog_error, sizeof(spoolman_catalog_error), "%s", error);
        else {
            spoolman_catalog_error[0] = 0; spoolman_catalog_count = fill.count; spoolman_catalog_truncated = fill.truncated;
            memcpy(spoolman_catalog, fill.list, (size_t)fill.count * sizeof(fill.list[0]));
        }
        spoolman_catalog_gen = job.gen; spoolman_catalog_valid = 1;
        spoolman_catalog_loading = 0;
    }
    pthread_mutex_unlock(&spoolman_catalog_mutex);
    free(fill.list);
    return NULL;
}

/* POST /api/spoolman/catalog/refresh -- starts (or no-ops if one is already running) a fetch. */
static void spoolman_catalog_refresh_response(int fd) {
    if (!spools_open(fd)) return;
    if (!spools.spoolman_enabled) { spools_fail_code(fd, 409, "spoolman_catalog_off", "Spoolman integration is disabled"); return; }
    if (!spools.spoolman_url[0]) { spools_fail_code(fd, 400, "spoolman_no_url", "Set the Spoolman server URL first"); return; }
    const unsigned gen = spoolman_generation();
    pthread_mutex_lock(&spoolman_catalog_mutex);
    /* A read that runs for an earlier server does not count: this one starts its own, and the old one is dropped. */
    int already = spoolman_catalog_loading && spoolman_catalog_job_gen == gen;
    unsigned serial = 0;
    if (!already) { spoolman_catalog_loading = 1; spoolman_catalog_job_gen = gen; serial = ++spoolman_catalog_serial; }
    pthread_mutex_unlock(&spoolman_catalog_mutex);
    if (!already) {
        spoolman_catalog_job *job = calloc(1, sizeof(*job));
        int started = 0;
        if (job) {
            memcpy(job->url, spools.spoolman_url, sizeof(job->url));
            memcpy(job->auth, spools.spoolman_basic_auth, sizeof(job->auth));
            job->gen = gen; job->serial = serial;
            pthread_t thread;
            started = pthread_create(&thread, NULL, spoolman_catalog_worker, job) == 0;
            if (started) pthread_detach(thread);
            else free(job);
        }
        if (!started) {
            pthread_mutex_lock(&spoolman_catalog_mutex);
            if (serial == spoolman_catalog_serial) spoolman_catalog_loading = 0;
            pthread_mutex_unlock(&spoolman_catalog_mutex);
            spools_fail_code(fd, 500, "spoolman_start_failed", "Cannot start the request");
            return;
        }
    }
    spools_reply(fd, 202, "{\"ok\":true}\n");
}

/* Read-only projection for the small display. Never refresh the remote catalog,
 * resolve links or account for usage from a display request. Page numbers start at 0. */
static void spoolman_linked_response(int fd, const char *query) {
    enum { page_size = 2 };
    int page = 0;
    if (query) {
        if (strncmp(query, "page=", 5) || !query[5]) goto bad_page;
        for (const char *p = query + 5; *p; ++p) {
            if (*p < '0' || *p > '9') goto bad_page;
            page = page * 10 + (*p - '0');
            if (page * page_size >= SPOOLS_MAX) goto bad_page;
        }
    }
    if (!spools.spoolman_enabled || !spools.spoolman_url[0]) {
        spools_fail_code(fd, 409, "spoolman_catalog_off", "Spoolman integration is disabled");
        return;
    }
    char body[4096];
    json_builder b = {body, 0, sizeof(body), 0};
    int total = 0, first = page * page_size;
    json_builder_printf(&b, "{\"spools\":[");
    for (int i = 0; i < spools.count; ++i) {
        const spool_entry *s = &spools.spools[i];
        if (s->archived || !s->spoolman_id[0] || s->spoolman_stale || s->spoolman_miss) continue;
        int offset = total++ - first;
        if (offset < 0 || offset >= page_size) continue;
        json_builder_printf(&b, "%s{\"spoolman_id\":", offset ? "," : "");
        json_builder_string(&b, s->spoolman_id);
        json_builder_printf(&b, ",\"brand\":"); json_builder_string(&b, s->brand);
        json_builder_printf(&b, ",\"name\":"); json_builder_string(&b, s->name);
        json_builder_printf(&b, ",\"material\":"); json_builder_string(&b, s->material);
        json_builder_printf(&b, ",\"color\":"); json_builder_string(&b, s->color);
        json_builder_printf(&b, ",\"remaining_g\":%.0f}", s->remaining);
    }
    json_builder_printf(&b, "],\"total\":%d}", total);
    if (b.failed) spools_fail(fd, 500, "Linked spool page too large");
    else respond(fd, 200, "OK", "application/json; charset=utf-8", b.data, b.length);
    return;
bad_page:
    spools_fail(fd, 400, "Invalid linked spool page");
}

/* GET /api/spoolman/catalog -- the cached result of the last refresh. */
static void spoolman_catalog_response(int fd) {
    if (!spools.spoolman_enabled) { spools_fail_code(fd, 409, "spoolman_catalog_off", "Spoolman integration is disabled"); return; }
    const unsigned gen = spoolman_generation();
    pthread_mutex_lock(&spoolman_catalog_mutex);
    /* What was read under another generation of the server settings is another server's list: it is not served. The
     * page ties what it shows and what the user chose to `gen` and sends it back with "Send selected". */
    const int usable = spoolman_catalog_valid && spoolman_catalog_gen == gen;
    const int count = usable ? spoolman_catalog_count : 0;
    /* The builder does not grow: room for the worst case of every entry (a name and a material of escapes only). */
    size_t cap = 1024 + (size_t)count * 960;
    json_builder b = {malloc(cap), 0, cap, 0};
    if (!b.data) { pthread_mutex_unlock(&spoolman_catalog_mutex); spools_fail(fd, 500, "Out of memory"); return; }
    json_builder_printf(&b, "{\"gen\":%u,\"loading\":%s,\"error\":", gen,
                        spoolman_catalog_loading && spoolman_catalog_job_gen == gen ? "true" : "false");
    json_builder_string(&b, usable ? spoolman_catalog_error : "Not fetched yet");
    json_builder_printf(&b, ",\"spools\":[");
    for (int i = 0; i < count; ++i) {
        const spoolman_spool *e = &spoolman_catalog[i];
        json_builder_printf(&b, "%s{\"id\":\"%s\",\"name\":", i ? "," : "", e->spoolman_id);
        json_builder_string(&b, e->name);
        json_builder_printf(&b, ",\"material\":");
        json_builder_string(&b, e->material);
        json_builder_printf(&b, ",\"color\":\"%s\",\"remaining\":%.1f}", e->color, e->have_remaining ? e->remaining : 0.0);
    }
    json_builder_printf(&b, "],\"truncated\":%s}\n", usable && spoolman_catalog_truncated ? "true" : "false");
    pthread_mutex_unlock(&spoolman_catalog_mutex);
    if (b.failed) spools_fail_code(fd, 500, "spoolman_catalog_too_large", "Catalog response is too large");
    else respond(fd, 200, "OK", "application/json; charset=utf-8", b.data, b.length);
    free(b.data);
}
