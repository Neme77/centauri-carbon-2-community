#ifndef CC2_COMMUNITY_FIRMWARE_VERSION
#define CC2_COMMUNITY_FIRMWARE_VERSION "4.4"
#endif
#define main cc2_application_main
#include "../src/main.c"
#undef main
#include <assert.h>
#include <glob.h>

static const char saved_buttons[]="[{\"label\":\"Read temperatures\",\"gcode\":\"M105\"}]";

static int rename_count,fail_rename,crash_rename,write_count,fail_write,rpcs;
static int replace_fixture(const char *from,const char *to) {
    rename_count++;
    if(fail_rename&&rename_count==fail_rename){errno=ENOSPC;
        return -1;
    }
    int result=rename(from,to);
    if(!result&&crash_rename&&rename_count==crash_rename)_exit(73);
    return result;
}
static int write_fixture(const char *path,const char *data,size_t length) {
    if(fail_write&&++write_count==fail_write){errno=ENOSPC;
        return 0;
    }
    return bk_write_new(path,data,length);
}
static int no_rpc(const char *query,char **reply,size_t *length) {
    (void)query;
    (void)reply;
    (void)length;
    rpcs++;
    return -1;
}
static void checksum(char *text) {
    const char *data=NULL,*de=NULL;
    assert(bk_data_span(text,strlen(text),&data,&de));
    char hex[9];
    snprintf(hex,sizeof(hex),"%08x",bk_crc(data,(size_t)(de-data)));
    char *where=strstr(text,"\"crc32\":\"");
    assert(where);
    memcpy(where+9,hex,8);
}
static char *read_target(int i) {
    size_t n;
    int missing;
    char *p=bk_read(bk_target(i),bk_limits[i],&n,&missing);
    assert(p);
    return p;
}
static void check_old(char *old[4]) {
    for(int i=0;i<4;i++){char *data=read_target(i);
        assert(!strcmp(data,old[i]));
        free(data);
    }
}
static void seed(void) {
    plates_load();
    spools_load();
    assert(plates_available&&spools_available);
    plate_nozzle *n=&plates.nozzles[0];
    plates.nozzle_count=1;
    snprintf(n->id,sizeof(n->id),"2222222222222222");
    snprintf(n->name,sizeof(n->name),"0.4 Brass");
    n->diameter=.4;
    n->z=.025;
    plate_entry *p=&plates.plates[0];
    plates.count=1;
    snprintf(p->id,sizeof(p->id),"3333333333333333");
    snprintf(p->name,sizeof(p->name),"Textured PEI");
    p->side='A';
    p->z=.01;
    snprintf(p->measure,sizeof(p->measure),"4444444444444444");
    plate_entry *empty=&plates.plates[1];
    plates.count=2;
    snprintf(empty->id,sizeof(empty->id),"5555555555555555");
    snprintf(empty->name,sizeof(empty->name),"Uncalibrated B");
    empty->side='B';
    plate_measure *m=&plates.measures[0];
    plates.measure_count=1;
    snprintf(m->id,sizeof(m->id),"%s",p->measure);
    snprintf(m->plate,sizeof(m->plate),"%s",p->id);
    snprintf(m->nozzle,sizeof(m->nozzle),"%s",n->id);
    m->temp=60;
    m->measured=1700000000;
    m->mesh.x_count=m->mesh.y_count=3;
    m->mesh.x_pps=m->mesh.y_pps=3;
    m->mesh.min_x=m->mesh.min_y=6;
    m->mesh.max_x=m->mesh.max_y=246;
    m->mesh.tension=.2;
    snprintf(m->mesh.algo,sizeof(m->mesh.algo),"bicubic");
    for(int i=0;i<9;i++)m->mesh.points[i]=.001*i;
    m->has_prior=1;
    m->prior_measured=1600000000;
    m->prior=m->mesh;
    m->prior.points[0]=.5;
    snprintf(plates.current,sizeof(plates.current),"%s",p->id);
    snprintf(plates.nozzle,sizeof(plates.nozzle),"%s",n->id);
    plates.match=1;
    assert(!plates_save());
    spool_entry *sp=&spools.spools[0];
    spools.count=1;
    spools.enabled=1;
    snprintf(sp->id,sizeof(sp->id),"1111111111111111");
    snprintf(sp->name,sizeof(sp->name),"PLA matte");
    snprintf(sp->material,sizeof(sp->material),"PLA");
    snprintf(sp->color,sizeof(sp->color),"#abcdef");
    snprintf(sp->optical,sizeof(sp->optical),"transparent");
    sp->net=1000;
    sp->remaining=998;
    sp->diameter=1.75;
    sp->density=1.24;
    sp->created=1700000000;
    snprintf(spools.slots[1].spool,sizeof(spools.slots[1].spool),"%s",sp->id);
    spools.log_count=1;
    spool_event *e=&spools.log[0];
    e->kind='p';
    e->slot=1;
    e->time=1700000001;
    e->grams=-2;
    snprintf(e->spool,sizeof(e->spool),"%s",sp->id);
    assert(!spools_save());
    sp->remaining=991.875;
    spools_dirty=1;
    spools_unsaved=6.125;
    const char *prefs="{\"language\":\"pl\",\"theme\":\"nord\",\"quick1\":\"home:ALL\",\"quick2\":\"light:toggle\",\"quick3\":\"system:fans_off\",\"quick4\":\"page:bed\",\"camera_persistent\":true}\n";
    assert(preferences_write_custom(prefs,saved_buttons));
    assert(bk_write_new(material_presets_path,default_material_presets,strlen(default_material_presets)));
    const char *secret="PRIVATE-LAN-AND-MQTT-CREDENTIALS";
    assert(bk_write_new(mqtt_config_path,secret,strlen(secret)));
}
static char *api_call(const char *path,const char *extra,const char *body,size_t length,
                      mqtt_client *mqtt,console_state *console,int status) {
    int pair[2];
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    char request[1024];
    snprintf(request,sizeof(request),"POST %s HTTP/1.1\r\nHost: localhost\r\n%s\r\n",path,extra);
    if(!strncmp(path,"/api/plates/reset",17))
        plate_reset_response(pair[0],!strcmp(path,"/api/plates/reset/backup"),request,body,length,mqtt,console);
    else bk_response(pair[0],path,request,body,length,mqtt,console);
    shutdown(pair[0],SHUT_WR);
    char *reply=calloc(1,BK_MAX+4096);
    assert(reply);
    size_t used=0;
    ssize_t n;
    while((n=read(pair[1],reply+used,BK_MAX+4095-used))>0)used+=(size_t)n;
    char prefix[32];
    snprintf(prefix,sizeof(prefix),"HTTP/1.1 %d ",status);
    assert(!strncmp(reply,prefix,strlen(prefix)));
    close(pair[0]);
    close(pair[1]);
    return reply;
}
static void reset_cases(mqtt_client *mqtt,console_state *console) {
    const char *path="/api/plates/reset/backup", *auth="X-CC2-LAN: TEST-CODE\r\n";
    free(api_call(path,"","",0,mqtt,console,401));
    free(api_call("/api/plates/reset",auth,"RESET",5,mqtt,console,409));
    plates_cal.stage=CAL_PROBING;
    free(api_call(path,auth,"",0,mqtt,console,409));
    plates_cal.stage=0;
    plates_late.state=1;
    free(api_call(path,auth,"",0,mqtt,console,409));
    plates_late.state=0;
    plates.pending[0]='x';
    free(api_call(path,auth,"",0,mqtt,console,409));
    plates.pending[0]=0;
    assert(!link(plates_path,"plates.alias"));
    free(api_call(path,auth,"",0,mqtt,console,409));
    assert(!unlink("plates.alias"));
    char *before=read_target(2);
    char body[39]="RESET ";
    for(int pass=0;pass<5;pass++) {
        char *reply=api_call(path,auth,"",0,mqtt,console,200);
        char *line=strstr(reply,"\r\n\r\n")+4;
        assert(line[32]=='\n');
        memcpy(body+6,line,32);
        backup_data *copy=calloc(1,sizeof(*copy));
        assert(copy&&bk_parse(line+33,strlen(line+33),copy));
        assert(copy->sections==BK_PLATES && copy->plate_data.count==2 && copy->plate_data.measure_count==1);
        assert(copy->plate_data.nozzle_count==1 && copy->plate_data.measures[0].has_prior);
        free(copy);free(reply);
        if(pass==0)plate_reset.expires=monotonic_ms()-1;
        if(pass==1)mqtt->bed_target=50;
        if(pass==2){plates.match=!plates.match;assert(!plates_save());}
        if(pass==3){assert(!rename(plates_path,"held"));assert(!symlink("held",plates_path));}
        free(api_call("/api/plates/reset",auth,body,38,mqtt,console,pass==4?200:409));
        if(pass==1)mqtt->bed_target=0;
        if(pass==2){plates.match=!plates.match;assert(!plates_save());}
        if(pass==3){assert(!unlink(plates_path));assert(!rename("held",plates_path));}
        if(pass!=4){char *now=read_target(2);assert(!strcmp(before,now));free(now);}
    }
    free(before);
    assert(access(plates_path,F_OK)&&errno==ENOENT);
    assert(plates_available&&!plates.count&&!plates.nozzle_count&&!plates.measure_count&&!plates.match);
    assert(!plates.current[0]&&!plates.nozzle[0]&&!plates_z_valid&&!plates_cal.work_ready);
    assert(!plates_background_active()&&!plates_late_active()&&plates_blends.x.fd==-1);
    free(api_call("/api/plates/reset",auth,body,38,mqtt,console,409));
    plates_load();
    assert(plates_available&&!plates.count&&!plates.current[0]&&rpcs==0);
    puts("PASS plate reset: LAN, pending, links, timeout, cold guard, edits, portable backup, reload, no RPC");
}

static void api_guards_and_preview(const char *backup,size_t length) {
    mqtt_client mqtt;
    mqtt_init(&mqtt);
    mqtt.connected=mqtt.registered=mqtt.have_machine_status=1;
    mqtt.machine_status=1;
    mqtt.last_message=time(NULL);
    snprintf(mqtt.password,sizeof(mqtt.password),"TEST-CODE");
    mqtt.have_extruder_temp=mqtt.have_extruder_target=mqtt.have_bed_temp=mqtt.have_bed_target=1;
    mqtt.extruder_temp=mqtt.bed_temp=25;
    mqtt.extruder_target=mqtt.bed_target=0;
    console_state console;
    console_init(&console,"/tmp/not-a-printer");
    recovery_console=&console;
    int pair[2];
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    uds_init(&telemetry);
    telemetry.fd=pair[0];
    const char *status="{\"id\":11,\"result\":{\"eventtime\":1,\"status\":{\"print_stats\":{\"state\":\"standby\"}}}}";
    assert(uds_message(&telemetry,status,strlen(status)));
    assert(bk_ready(&mqtt,&console));
    mqtt.machine_status=2;
    assert(!bk_ready(&mqtt,&console));
    mqtt.machine_status=1;
    mqtt.extruder_temp=90;
    assert(!bk_ready(&mqtt,&console));
    mqtt.extruder_temp=25;
    mqtt.last_message-=60;
    assert(!bk_ready(&mqtt,&console));
    mqtt.last_message=time(NULL);
    telemetry.last_rx.tv_sec-=10;
    assert(!bk_ready(&mqtt,&console));
    clock_gettime(CLOCK_MONOTONIC,&telemetry.last_rx);
    console.busy=1;
    assert(!bk_ready(&mqtt,&console));
    console.busy=0;
    z_offset_pending=1;
    assert(!bk_ready(&mqtt,&console));
    z_offset_pending=0;
    atomic_store(&upload_busy,1);
    assert(!bk_ready(&mqtt,&console));
    atomic_store(&upload_busy,0);
    plates_cal.stage=CAL_PROBING;
    assert(!bk_ready(&mqtt,&console));
    plates_cal.stage=0;
    char size[24];
    snprintf(size,sizeof(size),"%zu",length);
    char *response=api_call("/api/backup/import/start","X-CC2-LAN: wrong\r\n",size,strlen(size),&mqtt,&console,401);
    free(response);
    response=api_call("/api/backup/import/start","X-CC2-LAN: TEST-CODE\r\n",size,strlen(size),&mqtt,&console,200);
    char token[33];
    assert(extract_json_string(strstr(response,"\r\n\r\n")+4,"token",token,sizeof(token)));
    free(response);
    char headers[160];
    snprintf(headers,sizeof(headers),"X-CC2-LAN: TEST-CODE\r\nX-CC2-Backup: %s\r\nX-CC2-Offset: 1\r\n",token);
    response=api_call("/api/backup/import/chunk",headers,backup,10,&mqtt,&console,400);
    free(response);
    assert(!backup_pending.received);
    for(size_t offset=0;offset<length;offset+=8192) {
        size_t chunk=length-offset;
        if(chunk>8192)chunk=8192;
        snprintf(headers,sizeof(headers),"X-CC2-LAN: TEST-CODE\r\nX-CC2-Backup: %s\r\nX-CC2-Offset: %zu\r\n",token,offset);
        response=api_call("/api/backup/import/chunk",headers,backup+offset,chunk,&mqtt,&console,200);
        free(response);
    }
    /* Restore onto a target with a damaged preferences file. Keep that file. */
    const char corrupt[]="{\"theme\":";
    assert(!plates_replace_file(ui_preferences_path,NULL,corrupt,sizeof(corrupt)-1,0600));
    response=api_call("/api/backup/import/finish",headers,"",0,&mqtt,&console,200);
    assert(strstr(response,"\"sections\":15"));
    free(response);
    assert(!backup_pending.upload&&backup_pending.preview);
    /* Edits after preview cannot be silently replaced. Other categories remain selectable. */
    spools.spools[0].remaining-=1;
    response=api_call("/api/backup/import/restore",headers,"8",1,&mqtt,&console,409);
    free(response);
    char *before_material=read_target(1);
    response=api_call("/api/backup/import/restore",headers,"1",1,&mqtt,&console,200);
    free(response);
    char *restored=custom_buttons_load();
    assert(restored&&!strcmp(restored,saved_buttons));
    free(restored);
    assert(!preferences_recovered());
    char corrupt_path[512];
    snprintf(corrupt_path,sizeof(corrupt_path),"%s.corrupt.??????",ui_preferences_path);
    glob_t copies;
    assert(!glob(corrupt_path,0,NULL,&copies)&&copies.gl_pathc==1);
    size_t old_size;
    char *quarantined=plates_read_file(copies.gl_pathv[0],512,&old_size);
    assert(quarantined&&!strcmp(quarantined,corrupt));
    free(quarantined);
    globfree(&copies);
    char *after_material=read_target(1);
    assert(!strcmp(before_material,after_material));
    free(before_material);
    free(after_material);
    assert(!backup_pending.preview&&!backup_pending.token[0]&&rpcs==0);
    backup_pending.upload=malloc(32);
    backup_pending.expires=monotonic_ms()-1;
    bk_tick();
    assert(!backup_pending.upload);
    reset_cases(&mqtt,&console);
    uds_close(&telemetry);
    close(pair[1]);
    console_destroy(&console);
    recovery_console=NULL;
    puts("PASS backup API: LAN, hot/printing/stale/busy guards, ordered chunks, server preview, edit conflict, selective restore and expiry");
}
static void backup_omits_default_custom_buttons(void) {
    size_t length;
    char *empty = bk_export(&length);
    assert(empty && !strstr(empty, "\"custom_buttons\""));
    backup_data *parsed=calloc(1,sizeof(*parsed));
    assert(parsed&&bk_parse(empty,length,parsed)&&!parsed->custom_buttons[0]);
    free(parsed);
    free(empty);
}

int main(void) {
    {
        bk_material_context context={{{0}},0};
        const char *high="{\"name\":\"PPS-CF10\",\"nozzle\":350,\"bed\":100,\"min\":330,\"max\":350}";
        yyjson_doc *d1=bk_json_doc(high,strlen(high)); assert(d1);
        assert(bk_material_item(yyjson_doc_get_root(d1),&context));
        yyjson_doc_free(d1);
        const char *too_high="{\"name\":\"BAD\",\"nozzle\":351,\"bed\":100,\"min\":330,\"max\":350}";
        yyjson_doc *d2=bk_json_doc(too_high,strlen(too_high)); assert(d2);
        assert(!bk_material_item(yyjson_doc_get_root(d2),&context));
        yyjson_doc_free(d2);
    }
    char directory[]="./backup-XXXXXX";
    assert(mkdtemp(directory)&&!chdir(directory));
    assert(bk_crc("123456789",9)==0xcbf43926U);
    const char *bad_json[]={"{\"a\":1,\"a\":2}","{\"a\":01}","{\"a\":NaN}","{\"a\":1e999}","{\"a\":1,}","[1,]","{\"a\":]}","{\"a\":\"\\ud800\"}","{\"a\":1,\"\\u0061\":2}","{} trailing"};
    for(size_t i=0;i<sizeof(bad_json)/sizeof(bad_json[0]);i++){yyjson_doc *d=bk_json_doc(bad_json[i],strlen(bad_json[i])); assert(!d);}
    {yyjson_doc *d=bk_json_doc("{\"a\":\"\\ud83d\\ude00\"}",20); assert(d); yyjson_doc_free(d);}
    seed();
    plates_uds=no_rpc;
    size_t length;
    char *backup=bk_export(&length);
    assert(backup&&length< BK_MAX);
    assert(strstr(backup,saved_buttons));
    const char empty_list[]="[  ]";
    char *prefs=read_target(0);
    assert(prefs&&preferences_write_custom(prefs,empty_list));
    backup_omits_default_custom_buttons();
    assert(!plates_replace_file(ui_preferences_path,NULL,prefs,strlen(prefs),0600));
    free(prefs);
    assert(!strstr(backup,"PRIVATE-LAN")&&!strstr(backup,"password")&&!strstr(backup,"autosave.cfg"));
    backup_data *data=calloc(1,sizeof(*data));
    assert(data&&bk_parse(backup,length,data));
    assert(data->sections==15&&data->plate_data.count==2&&data->plate_data.measure_count==1);
    assert(data->plate_data.match&&strstr(backup,"\"match_temperature\":true"));       /* the #296 setting travels with the plates */
    assert(data->plate_data.measures[0].has_prior&&data->plate_data.measures[0].prior_measured==1600000000&&
           data->plate_data.measures[0].prior.points[0]==.5);                         /* a kept previous mesh round-trips */
    {
        const char *mesh="{\"x_count\":3,\"y_count\":3,\"min_x\":0,\"max_x\":10,\"min_y\":0,\"max_y\":10,\"mesh_x_pps\":2,\"mesh_y_pps\":2,\"algo\":\"bicubic\",\"tension\":0.2,\"offset\":0,\"points\":[[0.1,0.1,0.1],[0.1,0.1,0.1],[0.1,0.1,0.1]]}";
        char text[1600];
        snprintf(text,sizeof(text),
            "{\"version\":2,\"current\":\"3333333333333333\",\"pending\":\"\",\"nozzle\":\"2222222222222222\","
            "\"nozzles\":[{\"id\":\"2222222222222222\",\"name\":\"Brass\",\"diameter\":0.40,\"z_offset\":0}],"
            "\"plates\":[{\"id\":\"3333333333333333\",\"name\":\"PEI\",\"side\":\"A\",\"z_offset\":0,\"measure\":\"4444444444444444\"}],"
            "\"uncalibrated\":[],\"measures\":[{\"id\":\"4444444444444444\",\"plate\":\"3333333333333333\",\"temp\":60,"
            "\"nozzle\":\"2222222222222222\",\"measured\":10,\"mesh\":%s,\"prior\":null}]}",mesh);
        plate_store rejected;
        yyjson_doc *d=bk_json_doc(text,strlen(text)); assert(d);
        assert(!bk_plates(yyjson_doc_get_root(d),&rejected));
        yyjson_doc_free(d);
    }
    {
        const char *plates_text="{\"version\":2,\"current\":\"\",\"pending\":\"\",\"nozzle\":\"\",\"nozzles\":[],\"plates\":[],\"uncalibrated\":[],\"measures\":[]";
        char probe[256]; plate_store *store=calloc(1,sizeof(*store)); assert(store);
        yyjson_doc *d;
        snprintf(probe,sizeof(probe),"%s}",plates_text); d=bk_json_doc(probe,strlen(probe)); assert(d&&bk_plates(yyjson_doc_get_root(d),store)&&!store->match); yyjson_doc_free(d);
        snprintf(probe,sizeof(probe),"%s,\"match_temperature\":false}",plates_text); d=bk_json_doc(probe,strlen(probe)); assert(d&&bk_plates(yyjson_doc_get_root(d),store)&&!store->match); yyjson_doc_free(d);
        snprintf(probe,sizeof(probe),"%s,\"match_temperature\":1}",plates_text); d=bk_json_doc(probe,strlen(probe)); assert(d&&!bk_plates(yyjson_doc_get_root(d),store)); yyjson_doc_free(d);
        free(store);
    }
    assert(!strcmp(data->spool_data.spools[0].optical,"transparent"));
    assert(data->spool_data.spools[0].remaining==991.875&&data->spool_data.log_count==1);
    char *stored=read_target(3);
    assert(strstr(stored,"998.000"));
    free(stored);
    assert(spools_dirty&&spools_unsaved==6.125);
    assert(plates.current[0]&&spools.slots[1].spool[0]&&rpcs==0);
    char *bad=malloc(length+64);
    assert(bad);
    snprintf(bad,length+64,"{\"schema\":1,%s",backup+1);
    assert(!bk_parse(bad,strlen(bad),data));
    memcpy(bad,backup,length+1);
    char *optical=strstr(bad,"\"optical\":\"transparent\"");
    assert(optical);
    memcpy(optical+strlen("\"optical\":\""),"unsupported",11);
    checksum(bad);
    assert(!bk_parse(bad,length,data));
    memcpy(bad,backup,length+1);
    char *model=strstr(bad,"\"model\":\"CC2\"");
    assert(model);
    model[11]='3';
    checksum(bad);
    assert(!bk_parse(bad,length,data));
    memcpy(bad,backup,length+1);
    char *firmware=strstr(bad,"\"firmware\":\"4.4\"");
    assert(firmware);
    firmware[14]='3';
    checksum(bad);
    /* A different firmware label does not change application schema 1. */
    assert(bk_parse(bad,length,data));
    firmware[14]='/';
    checksum(bad);
    assert(!bk_parse(bad,length,data));
    memcpy(bad,backup,length+1);
    char *ref=strstr(bad,"\"plate\":\"3333333333333333\"");
    assert(ref);
    ref[9]='9';
    checksum(bad);
    assert(!bk_parse(bad,length,data));
    memcpy(bad,backup,length+1);
    bad[length/2]^=1;
    assert(!bk_parse(bad,length,data));
    assert(bk_parse(backup,length,data));
    bk_inert(data);
    assert(!data->plate_data.current[0]&&!data->plate_data.pending[0]&&!data->plate_data.nozzle[0]);
    assert(data->plate_data.plates[0].z==.01&&data->plate_data.measures[0].mesh.points[8]==.008);
    assert(!data->spool_data.enabled&&!data->spool_data.job.active&&!data->spool_data.slots[1].spool[0]);
    assert(!strcmp(data->spool_data.slots[1].last,"1111111111111111")&&data->spool_data.log_count==1);
    char *parts[4]={strdup(data->preferences),strdup(data->materials),NULL,NULL};
    size_t sizes[4]={strlen(parts[0]),strlen(parts[1]),0,0};
    parts[2]=plates_encode(&data->plate_data,&sizes[2]);
    parts[3]=spools_encode(&data->spool_data,&sizes[3]);
    assert(parts[2]&&parts[3]);
    assert(bk_transaction(15,parts,sizes));
    char recovery_path[PATH_MAX_LOCAL];
    assert(bk_local_path(recovery_path,sizeof(recovery_path),"3.old"));
    size_t recovery_length;
    int recovery_missing;
    char *recovery_copy=bk_read(recovery_path,SPOOLS_FILE_MAX,&recovery_length,&recovery_missing);
    assert(recovery_copy&&strstr(recovery_copy,"991.875"));
    free(recovery_copy);
    plates=data->plate_data;
    spools=data->spool_data;
    spools_dirty=0;
    assert(bk_recover());
    assert(rpcs==0);
    char *old[4];
    for(int i=0;i<4;i++)old[i]=read_target(i);
    free(parts[0]);
    parts[0]=strdup("{\"language\":\"it\"}\n");
    sizes[0]=strlen(parts[0]);
    bk_replace=replace_fixture;
    fail_rename=2;
    rename_count=0;
    assert(!bk_transaction(15,parts,sizes));
    assert(bk_recover());
    check_old(old);
    assert(running);
    fail_rename=0;
    bk_stage_write=write_fixture;
    fail_write=2;
    write_count=0;
    assert(!bk_transaction(15,parts,sizes));
    check_old(old);
    assert(bk_recover());
    fail_write=0;
    /* Crash immediately after one target rename; the next process restores ALL. */
    pid_t child=fork();
    assert(child>=0);
    if(!child){rename_count=0;
        crash_rename=1;
        (void)bk_transaction(15,parts,sizes);
        _exit(99);
    }
    int status;
    assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==73);
    assert(bk_recover());
    check_old(old);
    assert(bk_recover());
    assert(!rename(ui_preferences_path,"prefs.original"));
    assert(!symlink(mqtt_config_path,ui_preferences_path));
    assert(!bk_transaction(1,parts,sizes));
    assert(!unlink(ui_preferences_path));
    assert(!rename("prefs.original",ui_preferences_path));
    check_old(old);
    /* Missing old targets are removed, not invented, during startup recovery. */
    assert(!mkdir("missing-targets",0700)&&!chdir("missing-targets"));
    child=fork();
    assert(child>=0);
    if(!child){rename_count=0;
        crash_rename=1;
        (void)bk_transaction(3,parts,sizes);
        _exit(99);
    }
    assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==73);
    assert(bk_recover());
    assert(access(ui_preferences_path,F_OK)&&access(material_presets_path,F_OK));
    assert(!chdir(".."));
    api_guards_and_preview(backup,length);
    for(int i=0;i<4;i++)free(old[i]);
    bk_free_sections(parts);
    free(data);
    free(bad);
    free(backup);
    puts("PASS backup: unsaved inventory export, exact meshes, credentials exclusion, pure validation, inert import, failed-write/rename and crash recovery, symlink refusal");
    return 0;
}
