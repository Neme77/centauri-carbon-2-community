#include "connections/json.h"

enum { CUSTOM_BUTTON_MAX = 8, CUSTOM_LABEL_MAX = 48, CUSTOM_JSON_MAX = 9500, UI_PREFERENCES_MAX = 10000 };

static int custom_text_valid(const char *text, size_t max, int multiline) {
    if (!text || strlen(text) > max) return 0;
    int nonblank = 0;
    for (const unsigned char *c = (const unsigned char *)text; *c; ++c) {
        if ((*c < 32 && !(multiline && (*c == '\n' || *c == '\r' || *c == '\t'))) || *c == 127) return 0;
        if (!isspace(*c)) nonblank = 1;
    }
    return nonblank;
}

static int custom_buttons_valid(const ng_json *json, int array) {
    if (array < 0 || json->v[array].type != '[' || json->v[array].count > CUSTOM_BUTTON_MAX) return 0;
    for (int i = array + 1; i < json->v[array].next; i = json->v[i].next) {
        if (json->v[i].type != '{' || json->v[i].count != 2 ||
            !custom_text_valid(ng_string(json, i, "label"), CUSTOM_LABEL_MAX, 0) ||
            !custom_text_valid(ng_string(json, i, "gcode"), CONSOLE_COMMAND_MAX - 1, 1)) return 0;
    }
    return 1;
}

/* Return the array's exact JSON for the revision and for preserving it across preference saves. */
static const char *custom_buttons_member(const char *object, const char *end, const char **array_end) {
    const char *array = json_member(object, end, "custom_buttons");
    if (!array || *array != '[') return NULL;
    *array_end = json_container_end(array, end);
    return *array_end ? array : NULL;
}

static char *custom_buttons_load(void) {
    size_t length = 0;
    char *file = plates_read_file(ui_preferences_path, UI_PREFERENCES_MAX, &length);
    if (!file) return errno == ENOENT ? strdup("[]") : NULL;
    ng_json json;
    char *list = NULL;
    if (ng_json_parse(&json, file, length) && json.v[0].type == '{') {
        int index = ng_member(&json, 0, "custom_buttons");
        if (index < 0) list = strdup("[]");
        else if (custom_buttons_valid(&json, index)) {
            const char *array_end;
            const char *array = custom_buttons_member(json_skip_space(file, file + length), file + length, &array_end);
            if (array && array_end - array <= CUSTOM_JSON_MAX) list = strndup(array, (size_t)(array_end - array));
        }
    }
    free(file);
    return list;
}

/* Insert the custom list into a canonical preferences document, or replace just
 * its existing member. Keep an empty list implicit for older installations. */
static char *preferences_with_custom(const char *prefs, const char *list) {
    size_t length = strlen(prefs);
    const char *root = json_skip_space(prefs, prefs + length);
    const char *end = root < prefs + length && *root == '{' ? json_container_end(root, prefs + length) : NULL;
    if (!end || json_skip_space(end, prefs + length) != prefs + length) return NULL;
    const char *array_end;
    const char *array = custom_buttons_member(root, end, &array_end);
    char *merged = malloc(length + strlen(list) + 24);
    if (!merged) return NULL;
    if (array) {
        snprintf(merged, length + strlen(list) + 24, "%.*s%s%s", (int)(array - prefs), prefs, list, array_end);
    } else if (!strcmp(list, "[]")) {
        strcpy(merged, prefs);
    } else {
        const char *separator = json_skip_space(root + 1, end) == end - 1 ? "" : ",";
        snprintf(merged, length + strlen(list) + 24, "%.*s%s\"custom_buttons\":%s}\n",
                 (int)(end - 1 - prefs), prefs, separator, list);
    }
    return merged;
}

static int preferences_write_custom(const char *prefs, const char *list) {
    char *merged = preferences_with_custom(prefs, list);
    if (!merged) return 0;
    int ok = plates_replace_file(ui_preferences_path, NULL, merged, strlen(merged), 0600) == 0;
    free(merged);
    return ok;
}

static void custom_buttons_reply(int fd, const char *list) {
    uint32_t revision = cc2_crc32_update(0, list, strlen(list));
    char body[CUSTOM_JSON_MAX + 80];
    int length = snprintf(body, sizeof(body), "{\"revision\":%u,\"buttons\":%s}\n", (unsigned)revision, list);
    respond(fd, 200, "OK", "application/json; charset=utf-8", body, (size_t)length);
}

static void custom_buttons_response(int fd, int put, const char *body, size_t length) {
    char *current = custom_buttons_load();
    if (!current) { plates_fail(fd, 503, "Cannot read custom console buttons"); return; }
    if (!put) {
        custom_buttons_reply(fd, current);
        free(current);
        return;
    }

    ng_json json;
    double revision;
    const char *root = json_skip_space(body, body + length), *array_end;
    const char *array = NULL;
    if (length <= CUSTOM_JSON_MAX + 80 && ng_json_parse(&json, body, length) &&
        ng_number(&json, 0, "revision", &revision) && custom_buttons_valid(&json, ng_member(&json, 0, "custom_buttons")))
        array = custom_buttons_member(root, body + length, &array_end);
    if (!array || array_end - array > CUSTOM_JSON_MAX) {
        plates_fail(fd, 400, "Invalid custom console buttons");
    } else if (revision != cc2_crc32_update(0, current, strlen(current))) {
        plates_fail(fd, 409, "Custom buttons changed in another browser. Reload the list before editing.");
    } else {
        size_t prefs_length;
        char *prefs = plates_read_file(ui_preferences_path, UI_PREFERENCES_MAX, &prefs_length);
        const char *base = prefs ? prefs : errno == ENOENT ? "{}" : NULL;
        char *list = strndup(array, (size_t)(array_end - array));
        if (list && base && preferences_write_custom(base, list)) custom_buttons_reply(fd, list);
        else plates_fail(fd, 503, "Cannot save custom console buttons");
        free(prefs);
        free(list);
    }
    free(current);
}
