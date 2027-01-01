#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#include "../src/cc2_json.h"

int main(void) {
    /* Strict parse rejects empty, embedded NUL, leading zero, trailing garbage. */
    assert(!cc2_json_parse("", 0));
    assert(!cc2_json_parse("{\"a\":1}\0", 8));
    assert(!cc2_json_parse("{\"a\":01}", 8));
    assert(!cc2_json_parse("{} trailing", 11));
    assert(!cc2_json_parse("{\"a\":NaN}", 9));
    assert(!cc2_json_parse("{\"a\":1,}", 8));

    /* Pool parse: error code distinguishes syntax error vs. pool exhaustion. */
    char small[512];
    yyjson_read_err err;
    assert(!cc2_json_parse_pool_err("{bad", 4, small, sizeof(small), &err));
    assert(err.code != YYJSON_READ_ERROR_MEMORY_ALLOCATION);

    const char *big_ok = "{\"a\":[1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,"
                         "21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40]}";
    assert(!cc2_json_parse_pool_err(big_ok, strlen(big_ok), small, sizeof(small), &err));
    assert(err.code == YYJSON_READ_ERROR_MEMORY_ALLOCATION);
    yyjson_doc *doc = cc2_json_parse_pool_or_heap(big_ok, strlen(big_ok), small, sizeof(small));
    assert(doc && cc2_json_arr(yyjson_doc_get_root(doc), "a"));
    yyjson_doc_free(doc);

    /* Normal pool fit (no heap). */
    char pool[4096];
    const char *sample = "{\"s\":\"hi\",\"nul\":\"a\\u0000b\",\"i\":-5,\"max\":2147483647,\"min\":-2147483648,"
                         "\"big\":9223372036854775807,\"f\":1.5,\"b\":true,\"o\":{\"x\":1},\"a\":[1]}";
    doc = cc2_json_parse_pool_or_heap(sample, strlen(sample), pool, sizeof(pool));
    assert(doc);
    yyjson_val *root = yyjson_doc_get_root(doc);
    assert(cc2_json_str(root, "s") && !strcmp(cc2_json_str(root, "s"), "hi"));
    assert(!cc2_json_str(root, "nul")); /* embedded NUL rejected */
    char buf[3];
    assert(cc2_json_str_copy(root, "s", buf, sizeof(buf)) && !strcmp(buf, "hi"));
    char tiny[2];
    assert(!cc2_json_str_copy(root, "s", tiny, sizeof(tiny)));

    int iv = 0;
    assert(cc2_json_int(root, "i", &iv) && iv == -5);
    assert(cc2_json_int(root, "max", &iv) && iv == INT_MAX);
    assert(cc2_json_int(root, "min", &iv) && iv == INT_MIN);
    assert(!cc2_json_int(root, "big", &iv)); /* overflows int */
    assert(!cc2_json_int(root, "f", &iv));   /* float rejected by int getter */
    assert(!cc2_json_int(root, "s", &iv));   /* string rejected */

    long long lv = 0;
    assert(cc2_json_i64(root, "big", &lv) && lv == LLONG_MAX);

    double dv = 0;
    assert(cc2_json_num(root, "f", &dv) && dv == 1.5);

    int bv = 0;
    assert(cc2_json_bool(root, "b", &bv) && bv == 1);
    assert(!cc2_json_bool(root, "i", &bv));

    assert(cc2_json_obj(root, "o") && !cc2_json_obj(root, "a"));
    assert(cc2_json_arr(root, "a") && !cc2_json_arr(root, "o"));
    assert(cc2_json_no_dup_keys(root));
    yyjson_doc_free(doc);

    /* Duplicate-key rejection: direct, escaped, and nested. */
    const char *dups[] = {
        "{\"a\":1,\"a\":2}",
        "{\"a\":1,\"\\u0061\":2}",
        "{\"x\":{\"k\":1,\"k\":2}}"
    };
    for (size_t i = 0; i < sizeof(dups) / sizeof(dups[0]); ++i) {
        doc = cc2_json_parse(dups[i], strlen(dups[i]));
        assert(doc && !cc2_json_no_dup_keys(yyjson_doc_get_root(doc)));
        yyjson_doc_free(doc);
    }

    /* Key-count cap bounds O(n^2) duplicate-key check. */
    char many[4096];
    size_t pos = 0;
    many[pos++] = '{';
    for (int i = 0; i <= CC2_JSON_MAX_OBJ_KEYS; ++i)
        pos += (size_t)snprintf(many + pos, sizeof(many) - pos, "%s\"k%d\":%d", i ? "," : "", i, i);
    many[pos++] = '}';
    many[pos] = '\0';
    doc = cc2_json_parse(many, pos);
    assert(doc && !cc2_json_no_dup_keys(yyjson_doc_get_root(doc)));
    yyjson_doc_free(doc);

    /* Depth cap (> CC2_JSON_MAX_DEPTH) rejected. */
    char deep[128];
    int depth = CC2_JSON_MAX_DEPTH + 2;
    assert((size_t)(depth * 2 + 2) < sizeof(deep));
    for (int i = 0; i < depth; ++i) deep[i] = '[';
    deep[depth] = '0';
    for (int i = 0; i < depth; ++i) deep[depth + 1 + i] = ']';
    deep[depth * 2 + 1] = '\0';
    doc = cc2_json_parse(deep, (size_t)(depth * 2 + 1));
    assert(doc && !cc2_json_no_dup_keys(yyjson_doc_get_root(doc)));
    yyjson_doc_free(doc);

    puts("PASS: cc2_json helpers, pool fallback, strict getters and duplicate-key caps");
    return 0;
}
