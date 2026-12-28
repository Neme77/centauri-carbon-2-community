/* Offline fixtures only. Reuse the simulated native reply of the restart test. */
#undef NDEBUG
#ifndef CC2_COMMUNITY_FIRMWARE_VERSION
#define CC2_COMMUNITY_FIRMWARE_VERSION "4.5"
#endif
#define main unused_panel_main
#define CC2_MAINTENANCE_LOCK "fixture-maintenance"
#define CC2_RFID_NATIVE_ROOT "fixture-no-rfid"
#define NCAL_STOCK_PATH "./autosave.cfg"
#include "../src/main.c"
#undef main
#include <assert.h>

static mqtt_client mc;
static console_state cs;
static char answer[2048],token[33];
static const char auth[]="POST /api/plates/native HTTP/1.1\r\nHost: localhost\r\nX-CC2-LAN: TEST-CODE\r\n\r\n";
static int call(const char *req,const char *op,int target){
    int q[2],f[2];assert(!socketpair(AF_UNIX,SOCK_STREAM,0,q)&&!socketpair(AF_UNIX,SOCK_STREAM,0,f));
    assert(object_query_fd<0);object_query_fd=q[0];
    char s[600];
    int n=snprintf(s,sizeof(s),"{\"id\":%lu,\"result\":{\"status\":{\"print_stats\":{\"state\":\"standby\",\"machine_status\":1},"
      "\"extruder\":{\"temperature\":21,\"target\":%d},\"heater_bed\":{\"temperature\":22,\"target\":0},\"motion_report\":{\"live_velocity\":0}}}}\003",
      object_query_id+1,target);
    assert(n>0&&n<(int)sizeof(s)&&write(q[1],s,(size_t)n)==n);
    ncal_response(f[0],req,op,strlen(op),&mc,&cs);
    close(f[0]);object_query_close();close(q[1]);
    size_t used=0;ssize_t got;
    while((got=read(f[1],answer+used,sizeof(answer)-1-used))>0)used+=(size_t)got;
    answer[used]=0;close(f[1]);
    int code;assert(sscanf(answer,"HTTP/1.1 %d",&code)==1);
    assert(!reboot_pending&&!reboot_launched);
    return code;
}
static void check(unsigned available,unsigned undo){
    int http=call(auth,"CHECK",0);
    if(http!=200)fprintf(stderr,"%s\nready %d %d %d %d\n",answer,ncal_ready(&mc,&cs),
        idle_restart_local(&mc,&cs),plate_reset_ready(&mc,&cs),!printer_change_blocked());
    assert(http==200);
    char *start=strstr(answer,"\"token\":\"");assert(start);
    memcpy(token,start+9,32);
    char expected[80];snprintf(expected,sizeof(expected),"\"present\":%u,\"undo\":%u,",available,undo);
    assert(strstr(answer,expected)&&!strstr(answer,"canvas_dev"));
}
static int apply(int undo,unsigned mask,int target){
    char op[64];
    assert(snprintf(op,sizeof(op),"%s %.32s%02u",undo?"UNDO!":"RESET",token,mask)==40);
    return call(auth,op,target);
}
static const char extras[]="#*#\n#*# [load_cell_probe]\n#*# tare_counts = 10200\n"
    "#*#\n#*# [stepper_z]\n#*# position_endstop = 5.2\n"
    "#*#\n#*# [extruder]\n#*# pid_Kd = 61.500269\n"
    "#*#\n#*# [canvas_dev]\n#*# unload_fila_dist = 560\n"
    "#*#\n#*# [bed_mesh cc2_0123456789abcdef]\n#*# version = 1\n";
static const char *path="./autosave.cfg";
static void permission_plan(char op[48]){
    assert(call(auth,"CHECK",0)==200&&strstr(answer,"\"mode_repair\":true"));
    assert(!strstr(answer,"\"present\"")&&!strstr(answer,"\"undo\""));
    char *start=strstr(answer,"\"token\":\"");assert(start);
    memcpy(token,start+9,32);
    assert(snprintf(op,48,"REPAIR %s",token)==39);
}
static void permissions(const char *data,size_t n){
    struct stat before,after;
    char op[48],hash[65],backup[180];
    ncal_digest(data,n,hash);
    snprintf(backup,sizeof(backup),"%s.cc2-mode-%s",path,hash);
    assert(bk_write_new(path,data,n)&&chmod(path,0777)==0);
    assert(!lstat(path,&before)&&call("", "CHECK",0)==401);
    permission_plan(op);
    assert(!lstat(path,&after)&&ncal_same_file(&before,&after,0777)&&ncal_missing(backup));
    assert(apply(0,1,0)==409&&call(auth,op,0)==409);
    permission_plan(op);ncal_plan.expires=0;
    assert(call(auth,op,0)==409&&ncal_missing(backup));
    permission_plan(op);op[7]=op[7]=='1'?'2':'1';
    assert(call(auth,op,0)==409&&ncal_missing(backup));
    permission_plan(op);mc.bed_target=50;assert(call(auth,op,0)==409);mc.bed_target=0;
    assert(ncal_missing(backup));
    permission_plan(op);assert(!rename(path,"old")&&bk_write_new(path,data,n)&&!chmod(path,0777));
    assert(call(auth,op,0)==409&&ncal_missing(backup)&&!unlink("old"));
    permission_plan(op);assert(!link(path,"alias")&&call(auth,op,0)==409&&!unlink("alias"));
    assert(!rename(path,"old")&&!symlink("old",path)&&call(auth,"CHECK",0)==409);
    assert(!unlink(path)&&!rename("old",path)&&ncal_missing(backup));
    assert(!chmod(path,0666)&&call(auth,"CHECK",0)==409);
    assert(!chmod(path,0755)&&call(auth,"CHECK",0)==409);
    assert(!chmod(path,04777)&&call(auth,"CHECK",0)==409);
    assert(!chmod(path,0777)&&bk_write_new(backup,"wrong",5));
    permission_plan(op);assert(call(auth,op,0)==409&&ncal_still(backup,"wrong",5));
    assert(!unlink(backup)&&!symlink(path,backup));
    permission_plan(op);assert(call(auth,op,0)==409&&!unlink(backup));
    permission_plan(op);assert(bk_write_new("./autosave.cfg.cc2-new","x",1));
    assert(call(auth,op,0)==409&&ncal_missing(backup)&&!unlink("./autosave.cfg.cc2-new"));
    assert(!lstat(path,&before)&&(before.st_mode&07777)==0777);
    permission_plan(op);assert(call(auth,op,50)==409);
    assert(!lstat(path,&after)&&ncal_same_file(&before,&after,0777));
    permission_plan(op);assert(call(auth,op,0)==200);
    assert(strstr(answer,"\"permissions_repaired\":true")&&strstr(answer,"\"backup_verified\":true"));
    assert(strstr(answer,hash)&&!strstr(answer,"restart_required")&&!ncal_wait);
    assert(!lstat(path,&after)&&ncal_same_file(&before,&after,0644)&&ncal_still(path,data,n));
    assert(!lstat(backup,&after)&&(after.st_mode&07777)==0600&&ncal_still(backup,data,n));
    assert(ncal_missing("./autosave.cfg.cc2-native-prev")&&ncal_missing(ncal_session));
    assert(call(auth,op,0)==409);
    check(31,0);
    assert(snprintf(op,sizeof(op),"REPAIR %s",token)==39&&call(auth,op,0)==409);
    check(31,0);
    assert(apply(0,1,0)==200&&ncal_wait&&ncal_still(backup,data,n));
    assert(!unlink(ncal_session));ncal_wait=0;
    check(30,1);
    assert(apply(1,1,0)==200&&ncal_still(path,data,n)&&ncal_still(backup,data,n));
    assert(!unlink(ncal_session));ncal_wait=0;
    assert(!unlink("./autosave.cfg.cc2-native-prev")&&!unlink(path)&&!unlink(backup));
    puts("NCAL_MODE_OK: read-only preview, isolation, races, verified copy, 0777 to 0644, new reset and undo");
}
int main(void){
    assert(ncal_firmware_supported(CC2_COMMUNITY_FIRMWARE_VERSION));
    const char *unsupported[] = {"", "0.0-dev", "4", ".5", "4.", "4.4", "4.6", "5.5", "4.50",
                                 "04.5", "4.05", " 4.5", "4.5 ", "4.+5", "4.5.0", "4.5-rc"};
    for (size_t i=0; i<sizeof(unsupported)/sizeof(*unsupported); ++i)
        assert(!ncal_firmware_supported(unsupported[i]));
    char dir[]="./native-XXXXXX";
    assert(mkdtemp(dir)&&!chdir(dir));
    printer_autosave_path=path;ncal_session="./restart";plates_path="./bed-plates.json";
    object_query_path="./no-native-socket";recovery_console=&cs;plates_load();
    assert(pthread_mutex_init(&cs.lock,NULL)==0);atomic_init(&cs.emergency_sent,0);
    mqtt_init(&mc);mc.connected=mc.registered=mc.have_machine_status=1;
    mc.machine_status=1;mc.last_message=time(NULL);strcpy(mc.password,"TEST-CODE");
    mc.have_extruder_temp=mc.have_extruder_target=mc.have_bed_temp=mc.have_bed_target=1;
    mc.extruder_temp=mc.bed_temp=24;mc.extruder_target=mc.bed_target=0;
    telemetry.fd=123;telemetry.ready=1;telemetry.have_print_state=1;strcpy(telemetry.print_state,"standby");
    telemetry.present=(1u<<U_ET)|(1u<<U_EG)|(1u<<U_BT)|(1u<<U_BG)|(1u<<U_LIVE_SPEED);
    telemetry.values[U_ET]=21;telemetry.values[U_BT]=20;
    clock_gettime(CLOCK_MONOTONIC,&telemetry.last_rx);
    plate_mesh m={.x_count=3,.y_count=3,.max_x=215,.max_y=220,.tension=.2};
    strcpy(m.algo,"lagrange");
    char a[4096],b[4096],adaptive[4096],data[16384];
    assert(autosave_format(a,sizeof(a),"default",&m)>0);
    m.points[1]=.15;assert(autosave_format(b,sizeof(b),"default1",&m)>0);
    m.points[1]=.2;assert(autosave_format(adaptive,sizeof(adaptive),"ADAPTIVE",&m)>0);
    int size=snprintf(data,sizeof(data),"\n" AUTOSAVE_MARKER "\n#*# DO NOT EDIT THIS BLOCK OR BELOW. The contents are auto-generated.\n"
        "#*#\n%s#*#\n%s%s#*#\n%s#*#\n#*# [input_shaper]\n#*# shaper_type_x = zv\n#*# shaper_freq_x = 51.4\n"
        "#*# shaper_type_y = mzv\n#*# shaper_freq_y = 48.8\n#*#\n#*# [z_compensation]\n"
        "#*# nozzle_calibrate_start = 130\n#*# nozzle_calibrate_diff = 10\n#*# nozzle_calibrate_datas = 0.1, 0.2, 0.3\n",
        a,b,extras,adaptive);
    assert(size>0&&size<(int)sizeof(data));
    permissions(data,(size_t)size);
#ifdef NCAL_MODE_FIXTURE_ONLY
    return 0;
#endif
    size_t n=(size_t)size; ncal_sections map;
    assert(ncal_scan(data,n,&map)&&map.present==31);
    for(unsigned mask=1;mask<=31;mask++){
        size_t k;char *x=ncal_strip(data,n,&map,mask,&k);
        assert(x&&k<n&&strstr(x,extras));
        for(unsigned j=0;j<5;j++)assert(!!strstr(x,ncal_heads[j])==!(mask&(1u<<j)));
        free(x);
    }
    puts("PASS 31 combinations, protected fields, community meshes");
    const char *bad[]={"#*# [bed_mesh default]\n","#*# mystery = 1\n","#*#  [bed_mesh default]\n",
        "#*# [INPUT_SHAPER]\n","#*# [bed_mesh    default]\n","#*# [bed_mesh ADAPTIVE]\n",AUTOSAVE_MARKER "\n","\r\n"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++){
        strcpy(data+n,bad[i]);assert(!ncal_scan(data,strlen(data),&map));data[n]=0;
    }
    assert(call("","CHECK",0)==401);
    assert(call(auth,"CHECK",0)==409);
    assert(bk_write_new(path,data,n)&&bk_write_new("./autosave_backup.cfg","KEEP",4));
    assert(!link(path,"alias")&&call(auth,"CHECK",0)==409&&!unlink("alias"));
    assert(!rename(path,"original")&&!symlink("original",path)&&call(auth,"CHECK",0)==409&&!unlink(path)&&!rename("original",path));
    strcpy(plates.current,"p");assert(call(auth,"CHECK",0)==409);plates.current[0]=0;
    mc.bed_target=55;assert(call(auth,"CHECK",0)==409);mc.bed_target=0;
    telemetry.values[U_LIVE_SPEED]=4;assert(call(auth,"CHECK",0)==409);telemetry.values[U_LIVE_SPEED]=0;
    check(31,0);ncal_plan.expires=0;assert(apply(0,7,0)==409);
    check(31,0);assert(apply(0,32,0)==409);
    check(31,0);assert(apply(0,7,50)==409&&ncal_still(path,data,n));
    check(31,0);assert(bk_write_new("./autosave.cfg.cc2-new","x",1));
    assert(apply(0,7,0)==409&&!unlink("./autosave.cfg.cc2-new"));
    check(31,0);assert(!unlink(path)&&bk_write_new(path,data+1,n-1));
    assert(apply(0,7,0)==409&&ncal_still(path,data+1,n-1));
    assert(!unlink(path)&&bk_write_new(path,data,n));
    puts("PASS auth, absent, malformed, links, mounted, heat, motion, expiry, invalid mask, late heat, busy, changes");
    check(31,0);assert(apply(0,13,0)==200&&ncal_wait&&apply(0,13,0)==409);
    assert(call(auth,"CHECK",0)==409);
    int form;
    assert(!printer_change_refusal("POST","/api/console/command","M112",4,&form));
    assert(printer_change_refusal("POST","/api/plates/mount","test",4,&form));
    assert(!unlink(ncal_session));ncal_wait=0;
    check(18,13);assert(apply(1,1,0)==409);
    check(18,13);assert(apply(1,13,0)==200&&ncal_still(path,data,n));
    assert(!unlink(ncal_session));ncal_wait=0;
    check(31,0);assert(apply(0,31,0)==200);
    assert(!unlink(ncal_session));ncal_wait=0;
    check(0,31);
    FILE *f=fopen(path,"ab");assert(f&&fputs("#*#\n",f)>=0&&!fclose(f));
    assert(apply(1,31,0)==409);
    check(0,0);
    assert(ncal_still("./autosave_backup.cfg","KEEP",4)&&ncal_missing(plates_path));
    puts("PASS selected reset, replay, restart, emergency, identical undo, later edit preserved");
    return 0;
}
