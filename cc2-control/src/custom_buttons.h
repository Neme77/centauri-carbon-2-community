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

/* An absent member is valid for files and backups from older versions. */
static int custom_buttons_extract(const char *text, size_t length, const char **list, size_t *size) {
    ng_json json;
    *list = NULL;
    *size = 0;
    if (!ng_json_parse(&json,text,length) || json.v[0].type != '{') return 0;
    int index = ng_member(&json,0,"custom_buttons");
    if (index < 0) return 1;
    if (!custom_buttons_valid(&json,index)) return 0;
    const char *end;
    *list = custom_buttons_member(json_skip_space(text,text+length),text+length,&end);
    if (!*list || end-*list > CUSTOM_JSON_MAX) return 0;
    *size = (size_t)(end-*list);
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

/* Walk the validated source in token order to preserve the other members,
 * including when the bad member uses an escaped key. */
static int preferences_drop_custom(char *file, size_t length) {
    ng_json json;
    if (!ng_json_parse(&json,file,length)) return 0;
    int custom = ng_member(&json,0,"custom_buttons");
    if (custom < 0) return 0;
    const char *end = file+length, *p = json_skip_space(file,end)+1, *previous = NULL;
    for (int i=1;i<json.v[0].next;i=json.v[i+1].next) {
        const char *key = json_skip_space(p,end);
        const char *value = json_skip_space(json_string_end(key,end),end)+1;
        p = json_skip_space(value,end);
        if (*p=='{' || *p=='[') p=json_container_end(p,end);
        else if (*p=='"') p=json_string_end(p,end);
        else while (*p!=',' && *p!='}') p++;
        p=json_skip_space(p,end);
        if (i+1==custom) {
            const char *from = previous ? previous : key;
            if (!previous && *p==',') p++;
            memmove(file+(from-file),p,(size_t)(end-p)+1);
            return 1;
        }
        previous=p++;
    }
    return 0;
}

static char *custom_buttons_load(void) {
    struct stat st;
    if (lstat(ui_preferences_path,&st)) return errno == ENOENT ? strdup("[]") : NULL;
    if (!S_ISREG(st.st_mode) || st.st_uid != geteuid() || st.st_nlink != 1) return NULL;
    if (st.st_size <= UI_PREFERENCES_MAX) {
        size_t length = 0;
        char *file = plates_read_file(ui_preferences_path,UI_PREFERENCES_MAX,&length);
        if (!file) return NULL;
        const char *list;
        size_t size;
        int valid = custom_buttons_extract(file,length,&list,&size);
        char *copy = valid ? (list ? strndup(list,size) : strdup("[]")) : NULL;
        if (!valid) {
            const char *repaired = preferences_drop_custom(file,length) ? file : NULL;
            if (preferences_quarantine(repaired)) copy = strdup("[]");
        }
        free(file);
        return copy;
    }
    return preferences_quarantine(NULL) ? strdup("[]") : NULL;
}

/* Insert the custom list into a canonical preferences document, or replace just
 * its existing member. */
static char *preferences_with_custom(const char *prefs, const char *list, int explicit_empty) {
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
    } else if (!explicit_empty && !strcmp(list,"[]")) {
        strcpy(merged,prefs);
    } else {
        const char *separator = json_skip_space(root + 1, end) == end - 1 ? "" : ",";
        snprintf(merged, length + strlen(list) + 24, "%.*s%s\"custom_buttons\":%s}\n",
                 (int)(end - 1 - prefs), prefs, separator, list);
    }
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
