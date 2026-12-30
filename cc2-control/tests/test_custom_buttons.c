#define main cc2_original_main
#include "../src/main.c"
#undef main
#include <assert.h>
#include <glob.h>

static void request(const char *body, const char *expected, int preferences) {
    int pair[2];
    char response[REQUEST_MAX];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    if (preferences) preferences_put_response(pair[0], body, strlen(body));
    else custom_buttons_response(pair[0], body != NULL, body, body ? strlen(body) : 0);
    close(pair[0]);
    size_t used=0;
    ssize_t len;
    while ((len=read(pair[1],response+used,sizeof(response)-1-used))>0) used+=(size_t)len;
    assert(used>0 && used<sizeof(response)-1);
    response[used]=0;
    close(pair[1]);
    if (!strstr(response, expected)) fprintf(stderr, "%s\n", response);
    assert(strstr(response, expected));
}

static void write_list(const char *expected, const char *next, const char *status) {
    char body[REQUEST_MAX];
    snprintf(body, sizeof(body), "{\"revision\":%u,\"custom_buttons\":%s}",
             (unsigned)cc2_crc32_update(0, expected, strlen(expected)), next);
    request(body, status, 0);
}

static void check_recovery_copy(const char *path, const char *original) {
    size_t size;
    char *copy=plates_read_file(path,1024,&size);
    assert(copy&&!strcmp(copy,original));
    free(copy);
}

static void check_archived_preferences(const char *pending, const char *original) {
    char pattern[1024];
    snprintf(pattern,sizeof(pattern),"%s.??????",pending);
    glob_t paths;
    assert(!glob(pattern,0,NULL,&paths)&&paths.gl_pathc==1);
    check_recovery_copy(paths.gl_pathv[0],original);
    assert(!unlink(paths.gl_pathv[0]));
    globfree(&paths);
}

static void corrupted_preferences_recovery(const char *prefs) {
    const char *truncated="{\"language\":\"en\",\"theme\":\"dark\"";
    assert(!plates_replace_file(prefs,NULL,truncated,strlen(truncated),0600));
    request(NULL,"\"preferences_recovered\":true",0);
    request(NULL,"\"buttons\":[]",0);
    char bad[1024];
    snprintf(bad,sizeof(bad),"%s.corrupt",prefs);
    check_recovery_copy(bad,truncated);

    request("{\"theme\":\"ember\"}","200 OK",1);
    assert(!strcmp(preferences_theme(),"ember"));
    request(NULL,"\"preferences_recovered\":false",0);
    check_archived_preferences(bad,truncated);
    assert(!unlink(prefs));
}

static void invalid_custom_buttons_keep_preferences(const char *prefs) {
    const char *incompatible="{\"language\":\"pl\",\"theme\":\"nord\","
        "\"custom_buttons\":[{\"label\":\"A\",\"gcode\":\"M105\",\"icon\":\"x\"}],"
        "\"quick1\":\"home:ALL\",\"camera_persistent\":true,\"printer_name\":\"Farm 4\"}";
    assert(!plates_replace_file(prefs,NULL,incompatible,strlen(incompatible),0600));
    request(NULL,"\"buttons\":[]",0);
    assert(!strcmp(preferences_language(),"pl")&&!strcmp(preferences_theme(),"nord"));
    assert(!strcmp(preferences_quick_action(0),"home:ALL")&&preferences_camera_persistent());
    assert(!strcmp(printer_name_get(),"Farm 4"));
    request(NULL,"\"preferences_recovered\":true",0);
    char bad[1024];
    snprintf(bad,sizeof(bad),"%s.corrupt",prefs);
    check_recovery_copy(bad,incompatible);

    write_list("[]","[{\"label\":\"Temperature\",\"gcode\":\"M105\"}]","200 OK");
    request(NULL,"\"preferences_recovered\":false",0);
    request(NULL,"Temperature",0);
    assert(!strcmp(printer_name_get(),"Farm 4"));
    check_archived_preferences(bad,incompatible);
    assert(!unlink(prefs));
}

static void custom_button_size_limits(void) {
    char list[REQUEST_MAX], compact[REQUEST_MAX], label[101]={0}, gcode[1027]={0};
    for (int i=0;i<48;i++) memcpy(label+2*i,"\\\"",2);
    for (int i=0;i<511;i++) memcpy(gcode+2*i,"\\\\",2);
    char *p=list;
    *p++='[';
    for (int i=0;i<8;i++) {
        int n=snprintf(p,(size_t)(list+sizeof(list)-p),"%s{\"label\":\"%s\",\"gcode\":\"%s\"}",i?",":"",label,gcode);
        assert(n>0);
        p+=n;
    }
    assert(p-list<9500);
    *p=']'; p[1]=0;
    strcpy(compact,list);
    memset(p,' ',(size_t)(list+9499-p));
    list[9499]=']';
    list[9500]=0;
    write_list("[]",list,"200 OK");
    request(NULL,compact,0);

    char too_big[9600];
    memcpy(too_big,list,9499);
    memset(too_big+9499,' ',80);
    memcpy(too_big+9579,"]",2);
    write_list(compact,too_big,"400 Bad Request");
    snprintf(too_big,sizeof(too_big),"[{\"label\":\"%sA\",\"gcode\":\"M105\"}]",label);
    write_list(compact,too_big,"400 Bad Request");
    snprintf(too_big,sizeof(too_big),"[{\"label\":\"A\",\"gcode\":\"%sA\"}]",gcode);
    write_list(compact,too_big,"400 Bad Request");
    snprintf(too_big,sizeof(too_big),"[%s]",
        "{\"label\":\"A\",\"gcode\":\"M105\"},{\"label\":\"A\",\"gcode\":\"M105\"},"
        "{\"label\":\"A\",\"gcode\":\"M105\"},{\"label\":\"A\",\"gcode\":\"M105\"},"
        "{\"label\":\"A\",\"gcode\":\"M105\"},{\"label\":\"A\",\"gcode\":\"M105\"},"
        "{\"label\":\"A\",\"gcode\":\"M105\"},{\"label\":\"A\",\"gcode\":\"M105\"},"
        "{\"label\":\"A\",\"gcode\":\"M105\"}");
    write_list(compact,too_big,"400 Bad Request");
    write_list(compact,"[]","200 OK");

    char request_text[REQUEST_MAX+1];
    int header=snprintf(request_text,sizeof(request_text),
        "PUT /api/console/custom-buttons HTTP/1.1\r\nContent-Length: %d\r\n\r\n",REQUEST_MAX);
    assert(http_request_complete(request_text,(size_t)header)==-1);
    char padded_body[REQUEST_MAX];
    memset(padded_body,' ',sizeof(padded_body)-1);
    const char empty[]="{\"revision\":0,\"custom_buttons\":[]}";
    memcpy(padded_body,empty,sizeof(empty)-1);
    padded_body[sizeof(padded_body)-1]=0;
    request(padded_body,"400 Bad Request",0);
}

int main(void) {
    char temporary[] = "/tmp/cc2-custom-XXXXXX", prefs[512];
    assert(mkdtemp(temporary));
    snprintf(prefs, sizeof(prefs), "%s/ui-preferences.json", temporary);
    ui_preferences_path = prefs;

    const char *saved = "[{\"label\":\"Probe \\\"status\\\"\",\"gcode\":\"M105\\nM114 ; Status\"}]";
    request(NULL, "\"buttons\":[]", 0);
    write_list("[]", saved, "200 OK");
    write_list("[]", "[]", "409 Conflict");
    write_list(saved, "[{\"label\":\" \",\"gcode\":\"M105\"}]", "400 Bad Request");
    write_list(saved, "[{\"label\":\"A\",\"gcode\":\"\\u0000M105\"}]", "400 Bad Request");
    request(NULL, saved, 0);
    request("{\"theme\":\"ember\"}", "200 OK", 1);
    assert(!strcmp(preferences_theme(), "ember"));
    request(NULL, saved, 0);
    struct stat stat;
    assert(!lstat(prefs, &stat) && (stat.st_mode & 0777) == 0600);
    write_list(saved, "[]", "200 OK");
    request(NULL, "\"buttons\":[]", 0);
    assert(!strcmp(preferences_theme(), "ember"));
    assert(!unlink(prefs));
    invalid_custom_buttons_keep_preferences(prefs);
    corrupted_preferences_recovery(prefs);
    custom_button_size_limits();
    assert(!unlink(prefs) && !rmdir(temporary));

    puts("PASS: custom console button persistence, validation and stale-write protection");
}
