#include "cc2_json.h"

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

static int custom_buttons_valid(yyjson_val *array) {
    if (!yyjson_is_arr(array) || yyjson_arr_size(array) > CUSTOM_BUTTON_MAX) return 0;
    size_t idx, max;
    yyjson_val *item;
    yyjson_arr_foreach(array, idx, max, item) {
        if (!yyjson_is_obj(item) || yyjson_obj_size(item) != 2 ||
            !custom_text_valid(cc2_json_str(item, "label"), CUSTOM_LABEL_MAX, 0) ||
            !custom_text_valid(cc2_json_str(item, "gcode"), CONSOLE_COMMAND_MAX - 1, 1)) return 0;
    }
    return 1;
}

/* An absent member is valid for files and backups from older versions.
 * Returns a newly allocated JSON string in *out_list (or NULL if absent). */
static int custom_buttons_extract_alloc(const char *text, size_t length, char **out_list) {
    *out_list = NULL;
    yyjson_doc *doc = cc2_json_parse(text, length);
    yyjson_val *root = doc ? yyjson_doc_get_root(doc) : NULL;
    if (!root || !yyjson_is_obj(root) || !cc2_json_no_dup_keys(root)) {
        yyjson_doc_free(doc);
        return 0;
    }
    yyjson_val *arr = yyjson_obj_get(root, "custom_buttons");
    if (!arr) { yyjson_doc_free(doc); return 1; }
    if (!custom_buttons_valid(arr)) { yyjson_doc_free(doc); return 0; }
    size_t size = 0;
    char *written = yyjson_val_write(arr, YYJSON_WRITE_NOFLAG, &size);
    yyjson_doc_free(doc);
    if (!written || size > CUSTOM_JSON_MAX) { free(written); return 0; }
    *out_list = written;
    return 1;
}

static int preferences_corrupt_path(char *out, size_t cap) {
    int length = snprintf(out,cap,"%s.corrupt",ui_preferences_path);
    return length > 0 && (size_t)length < cap;
}

static int preferences_recovered(void) {
    char path[PATH_MAX_LOCAL];
    struct stat st;
    return preferences_corrupt_path(path,sizeof(path)) && !lstat(path,&st) && S_ISREG(st.st_mode);
}

static int preferences_archive_name(char *path, size_t cap) {
    int length = snprintf(path,cap,"%s.corrupt.XXXXXX",ui_preferences_path);
    if (length < 0 || (size_t)length >= cap) return -1;
    return mkstemp(path);
}

static void preferences_recovery_saved(void) {
    if (!preferences_recovered()) return;
    char current[PATH_MAX_LOCAL], archive[PATH_MAX_LOCAL];
    if (!preferences_corrupt_path(current,sizeof(current))) return;
    int fd = preferences_archive_name(archive,sizeof(archive));
    if (fd < 0) return;
    if (close(fd) || rename(current,archive)) unlink(archive);
    else plates_sync_directory(archive);
}

static int preferences_quarantine(const char *repaired) {
    char path[PATH_MAX_LOCAL];
    struct stat st;
    if (lstat(ui_preferences_path,&st) || !S_ISREG(st.st_mode) ||
        st.st_uid != geteuid() || st.st_nlink != 1 ||
        !preferences_corrupt_path(path,sizeof(path))) return 0;
    int fd = open(path,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
    if (fd < 0 && errno == EEXIST) fd = preferences_archive_name(path,sizeof(path));
    if (fd < 0) return 0;
    if (close(fd) || (repaired ?
        plates_replace_file(ui_preferences_path,path,repaired,strlen(repaired),0600) :
        rename(ui_preferences_path,path))) {
        unlink(path);
        return 0;
    }
    if (!repaired) plates_sync_directory(path);
    printer_name_load();
    return 1;
}

/* Remove only the invalid custom_buttons member while preserving all other
 * preferences, including when the bad member used an escaped key. */
static char *preferences_drop_custom(const char *file, size_t length) {
    yyjson_doc *doc = cc2_json_parse(file, length);
    yyjson_val *root = doc ? yyjson_doc_get_root(doc) : NULL;
    if (!root || !yyjson_is_obj(root) || !cc2_json_no_dup_keys(root) ||
        !yyjson_obj_get(root, "custom_buttons")) {
        yyjson_doc_free(doc);
        return NULL;
    }
    yyjson_mut_doc *mdoc = yyjson_doc_mut_copy(doc, NULL);
    yyjson_doc_free(doc);
    if (!mdoc) return NULL;
    yyjson_mut_obj_remove_key(yyjson_mut_doc_get_root(mdoc), "custom_buttons");
    char *out = yyjson_mut_write(mdoc, YYJSON_WRITE_NOFLAG, NULL);
    yyjson_mut_doc_free(mdoc);
    return out;
}

static char *custom_buttons_load(void) {
    struct stat st;
    if (lstat(ui_preferences_path,&st)) return errno == ENOENT ? strdup("[]") : NULL;
    if (!S_ISREG(st.st_mode) || st.st_uid != geteuid() || st.st_nlink != 1) return NULL;
    if (st.st_size <= UI_PREFERENCES_MAX) {
        size_t length = 0;
        char *file = plates_read_file(ui_preferences_path,UI_PREFERENCES_MAX,&length);
        if (!file) return NULL;
        char *list = NULL;
        int valid = custom_buttons_extract_alloc(file,length,&list);
        char *copy = valid ? (list ? list : strdup("[]")) : NULL;
        if (!valid) {
            char *repaired = preferences_drop_custom(file,length);
            if (preferences_quarantine(repaired)) copy = strdup("[]");
            free(repaired);
        }
        free(file);
        return copy;
    }
    return preferences_quarantine(NULL) ? strdup("[]") : NULL;
}

/* Insert the custom list into a canonical preferences document, or replace just
 * its existing member. */
static char *preferences_with_custom(const char *prefs, const char *list, int explicit_empty) {
    yyjson_doc *pdoc = cc2_json_parse(prefs, strlen(prefs));
    yyjson_val *proot = pdoc ? yyjson_doc_get_root(pdoc) : NULL;
    if (!proot || !yyjson_is_obj(proot)) { yyjson_doc_free(pdoc); return NULL; }
    yyjson_doc *ldoc = cc2_json_parse(list, strlen(list));
    yyjson_val *lroot = ldoc ? yyjson_doc_get_root(ldoc) : NULL;
    if (!lroot || !yyjson_is_arr(lroot)) { yyjson_doc_free(pdoc); yyjson_doc_free(ldoc); return NULL; }
    if (!yyjson_obj_get(proot, "custom_buttons") && !explicit_empty && yyjson_arr_size(lroot) == 0) {
        yyjson_doc_free(pdoc); yyjson_doc_free(ldoc);
        return strdup(prefs);
    }
    yyjson_mut_doc *mdoc = yyjson_doc_mut_copy(pdoc, NULL);
    yyjson_doc_free(pdoc);
    if (!mdoc) { yyjson_doc_free(ldoc); return NULL; }
    yyjson_mut_val *mroot = yyjson_mut_doc_get_root(mdoc);
    yyjson_mut_val *marr = yyjson_val_mut_copy(mdoc, lroot);
    yyjson_doc_free(ldoc);
    if (!marr) { yyjson_mut_doc_free(mdoc); return NULL; }
    yyjson_mut_val *existing = yyjson_mut_obj_get(mroot, "custom_buttons");
    if (existing) {
        yyjson_mut_obj_replace(mroot, yyjson_mut_str(mdoc, "custom_buttons"), marr);
    } else {
        yyjson_mut_obj_add(mroot, yyjson_mut_str(mdoc, "custom_buttons"), marr);
    }
    size_t len = 0;
    char *written = yyjson_mut_write(mdoc, YYJSON_WRITE_NOFLAG, &len);
    yyjson_mut_doc_free(mdoc);
    if (!written) return NULL;
    char *merged = malloc(len + 2);
    if (merged) { memcpy(merged, written, len); merged[len] = '\n'; merged[len + 1] = 0; }
    free(written);
    return merged;
}

static int preferences_write_custom(const char *prefs, const char *list) {
    char *merged = preferences_with_custom(prefs,list,0);
    if (!merged) return 0;
    int ok = plates_replace_file(ui_preferences_path, NULL, merged, strlen(merged), 0600) == 0;
    free(merged);
    if (ok) preferences_recovery_saved();
    return ok;
}

static void custom_buttons_reply(int fd, const char *list) {
    uint32_t revision = cc2_crc32_update(0, list, strlen(list));
    char body[CUSTOM_JSON_MAX + 80];
    int length = snprintf(body, sizeof(body), "{\"revision\":%u,\"buttons\":%s,\"preferences_recovered\":%s}\n",
                          (unsigned)revision,list,preferences_recovered()?"true":"false");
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

    double revision = -1;
    char *list = NULL;
    if (length <= CUSTOM_JSON_MAX + 80) {
        yyjson_doc *doc = cc2_json_parse(body, length);
        yyjson_val *root = doc ? yyjson_doc_get_root(doc) : NULL;
        yyjson_val *arr = root && yyjson_is_obj(root) && cc2_json_no_dup_keys(root) &&
                          cc2_json_num(root, "revision", &revision)
                          ? yyjson_obj_get(root, "custom_buttons") : NULL;
        if (arr && custom_buttons_valid(arr)) {
            size_t lsize = 0;
            char *written = yyjson_val_write(arr, YYJSON_WRITE_NOFLAG, &lsize);
            if (written && lsize <= CUSTOM_JSON_MAX) list = written;
            else free(written);
        }
        yyjson_doc_free(doc);
    }
    if (!list) {
        plates_fail(fd, 400, "Invalid custom console buttons");
    } else if (revision != cc2_crc32_update(0, current, strlen(current))) {
        plates_fail(fd, 409, "Custom buttons changed in another browser. Reload the list before editing.");
    } else {
        size_t prefs_length;
        char *prefs = plates_read_file(ui_preferences_path, UI_PREFERENCES_MAX, &prefs_length);
        const char *base = prefs ? prefs : errno == ENOENT ? "{}" : NULL;
        if (base && preferences_write_custom(base, list)) custom_buttons_reply(fd, list);
        else plates_fail(fd, 503, "Cannot save custom console buttons");
        free(prefs);
    }
    free(list);
    free(current);
}
