#ifndef CC2_JSON_H
#define CC2_JSON_H

#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "yyjson.h"

/* Parse strict RFC 8259 JSON using a caller-provided fixed memory pool (no heap).
 * Rejects empty input or embedded NUL bytes. */
static inline yyjson_doc *cc2_json_parse_pool(const char *data, size_t len,
                                              void *pool, size_t pool_len) {
    if (!data || !len || memchr(data, '\0', len)) return NULL;
    yyjson_alc alc;
    if (!yyjson_alc_pool_init(&alc, pool, pool_len)) return NULL;
    return yyjson_read_opts((char *)data, len, YYJSON_READ_NOFLAG, &alc, NULL);
}

/* Parse strict RFC 8259 JSON using the default heap allocator.
 * Rejects empty input or embedded NUL bytes. */
static inline yyjson_doc *cc2_json_parse(const char *data, size_t len) {
    if (!data || !len || memchr(data, '\0', len)) return NULL;
    return yyjson_read_opts((char *)data, len, YYJSON_READ_NOFLAG, NULL, NULL);
}

/* Return a C string if `val` is a JSON string with no embedded NUL bytes. */
static inline const char *cc2_json_val_str(yyjson_val *val) {
    if (!yyjson_is_str(val)) return NULL;
    const char *s = yyjson_get_str(val);
    size_t len = yyjson_get_len(val);
    if (!s || memchr(s, '\0', len)) return NULL;
    return s;
}

static inline yyjson_val *cc2_json_obj(yyjson_val *obj, const char *key) {
    yyjson_val *v = yyjson_obj_get(obj, key);
    return yyjson_is_obj(v) ? v : NULL;
}

static inline yyjson_val *cc2_json_arr(yyjson_val *obj, const char *key) {
    yyjson_val *v = yyjson_obj_get(obj, key);
    return yyjson_is_arr(v) ? v : NULL;
}

static inline const char *cc2_json_str(yyjson_val *obj, const char *key) {
    return cc2_json_val_str(yyjson_obj_get(obj, key));
}

static inline int cc2_json_str_copy(yyjson_val *obj, const char *key,
                                    char *out, size_t cap) {
    yyjson_val *v = yyjson_obj_get(obj, key);
    const char *s = cc2_json_val_str(v);
    if (!s || !out || cap == 0) return 0;
    size_t len = yyjson_get_len(v);
    if (len >= cap) return 0;
    memcpy(out, s, len + 1);
    return 1;
}

static inline int cc2_json_val_int(yyjson_val *v, int *out) {
    if (!v || !out) return 0;
    if (yyjson_is_sint(v)) {
        int64_t n = yyjson_get_sint(v);
        if (n < INT_MIN || n > INT_MAX) return 0;
        *out = (int)n;
        return 1;
    }
    if (yyjson_is_uint(v)) {
        uint64_t n = yyjson_get_uint(v);
        if (n > (uint64_t)INT_MAX) return 0;
        *out = (int)n;
        return 1;
    }
    return 0;
}

static inline int cc2_json_int(yyjson_val *obj, const char *key, int *out) {
    return cc2_json_val_int(yyjson_obj_get(obj, key), out);
}

static inline int cc2_json_val_i64(yyjson_val *v, long long *out) {
    if (!v || !out) return 0;
    if (yyjson_is_sint(v)) {
        *out = (long long)yyjson_get_sint(v);
        return 1;
    }
    if (yyjson_is_uint(v)) {
        uint64_t n = yyjson_get_uint(v);
        if (n > (uint64_t)LLONG_MAX) return 0;
        *out = (long long)n;
        return 1;
    }
    return 0;
}

static inline int cc2_json_i64(yyjson_val *obj, const char *key, long long *out) {
    return cc2_json_val_i64(yyjson_obj_get(obj, key), out);
}

static inline int cc2_json_val_num(yyjson_val *v, double *out) {
    if (!v || !out || !yyjson_is_num(v)) return 0;
    double d = yyjson_get_num(v);
    if (!isfinite(d)) return 0;
    *out = d;
    return 1;
}

static inline int cc2_json_num(yyjson_val *obj, const char *key, double *out) {
    return cc2_json_val_num(yyjson_obj_get(obj, key), out);
}

static inline int cc2_json_val_bool(yyjson_val *v, int *out) {
    if (!v || !out || !yyjson_is_bool(v)) return 0;
    *out = yyjson_get_bool(v) ? 1 : 0;
    return 1;
}

static inline int cc2_json_bool(yyjson_val *obj, const char *key, int *out) {
    return cc2_json_val_bool(yyjson_obj_get(obj, key), out);
}

/* Recursively verify no JSON object contains duplicate keys (and cap nesting depth). */
static inline int cc2_json_no_dup_keys_depth(yyjson_val *v, int depth) {
    if (!v || depth > 32) return 0;
    if (yyjson_is_obj(v)) {
        size_t idx, max;
        yyjson_val *k, *val;
        yyjson_obj_foreach(v, idx, max, k, val) {
            const char *ks = yyjson_get_str(k);
            size_t kl = yyjson_get_len(k);
            size_t j = 0;
            yyjson_val *k2, *v2;
            yyjson_obj_foreach(v, j, max, k2, v2) {
                (void)v2;
                if (j >= idx) break;
                if (yyjson_get_len(k2) == kl && memcmp(yyjson_get_str(k2), ks, kl) == 0)
                    return 0;
            }
            if (!cc2_json_no_dup_keys_depth(val, depth + 1)) return 0;
        }
    } else if (yyjson_is_arr(v)) {
        size_t idx, max;
        yyjson_val *item;
        yyjson_arr_foreach(v, idx, max, item) {
            if (!cc2_json_no_dup_keys_depth(item, depth + 1)) return 0;
        }
    }
    return 1;
}

static inline int cc2_json_no_dup_keys(yyjson_val *v) {
    return cc2_json_no_dup_keys_depth(v, 0);
}

#endif
