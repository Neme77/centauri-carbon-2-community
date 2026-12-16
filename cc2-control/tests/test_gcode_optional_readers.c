/* New R4.10 integration checks only. Local socket pairs, a private temporary directory,
 * no printer client, no connection to a broker, no print submission. */
#undef NDEBUG
#define main control_do_not_run
#include "../src/main.c"
#undef main
#include <assert.h>
#ifdef NDEBUG
#error Test assertions must be active
#endif

/* Link with -Wl,--wrap=fgets. Set the hold after exactly ten complete
 * lines on the scan worker, independent of CPU speed or scheduler timing. */
static atomic_int lines_before_hold;
extern char *__real_fgets(char *, int, FILE *);
char *__wrap_fgets(char *p, int n, FILE *f) {
    char *s = __real_fgets(p,n,f);
    if (s && optional_mode == OPTIONAL_TEXT && atomic_load(&lines_before_hold)>0 &&
        atomic_fetch_sub(&lines_before_hold,1)==1) atomic_store(&gcode_read_hold,1);
    return s;
}
static void check_idle_worker(void) {
    for (int i=0; i<2000; ++i) {
        pthread_mutex_lock(&analysis_mutex);
        int ready = !analysis_running && !analysis_count && !analysis_reading[0];
        pthread_mutex_unlock(&analysis_mutex);
        if (ready) return;
        nanosleep(&(struct timespec){0,5000000L},NULL);
    }
    assert(0);
}
static unsigned char result410[32768];
static void reply410(int peer,int expected,const char *label) {
    size_t off=0;
    ssize_t n=0;
    while (off<sizeof(result410)-1 && (n=read(peer,result410+off,sizeof(result410)-1-off))>0) off+=(size_t)n;
    assert(n==0);
    close(peer);
    result410[off]=0;
    if (off<12 || atoi((char*)result410+9)!=expected || !strstr((char*)result410,label)) {
        fprintf(stderr,"Unexpected response: %.170s\n",result410);
        abort();
    }
}
static const char file410[]="internal\nlarge.gcode";
static void job410(int kind,int expected,const char *match) {
    int pair[2];
    assert(socketpair(AF_UNIX,SOCK_STREAM,0,pair)==0);
    assert(analysis_start(pair[0],kind,file410,strlen(file410))==1);
    reply410(pair[1],expected,match);
    check_idle_worker();
}
static FILE *example410(const char *file, int lots) {
    FILE *f=fopen(file,"wb"); assert(f);
    assert(fputs("; thumbnail begin 16x16 16\n; iVBORw0KGgoAAAAA\n; thumbnail end\nT0\n",f)>0);
    if(lots){
        char line[257];memset(line,'a',255);line[0]=';';line[255]='\n';line[256]=0;
        for(int i=0;i<81920;++i)assert(fwrite(line,1,256,f)==256);
    }
    assert(fputs("T1\nBED_MESH_CALIBRATE ADAPTIVE=1\n",f)>0);
    return f;
}
int main(void) {
    char dir[]="/var/tmp/cc2-r410-test-XXXXXX",path[256];
    assert(mkdtemp(dir)); gcode_internal_root=dir;
    snprintf(path,sizeof path,"%s/large.gcode",dir);
    assert(!fclose(example410(path,0)));
    analysis_start_until=monotonic_ms()+5000;
    assert(gcode_read_hold_now(NULL,NULL));
    job410(0,503,"homing");
    job410(1,503,"homing");
    job410(3,503,"homing");
    assert(!analysis_cached[0].valid && !analysis_cached[1].valid && layer_path_stats.read_blocked==3);
    puts("dispatch_before_telemetry_blocks_three_cold_jobs");
    int adaptive=0,tools[GCODE_TOOLS_MAX];size_t count=0;
    assert(!gcode_has_adaptive_mesh(dir,"large.gcode",&adaptive) && adaptive==1);
    assert(!gcode_detect_tools(dir,"large.gcode",tools,&count,NULL) && count==2 && tools[1]==1);
    puts("mandatory_tool_and_mesh_checks_unaffected");
    analysis_start_until=monotonic_ms()-1;
    assert(!gcode_read_hold_now(NULL,NULL));
    job410(0,200,"\"adaptive_mesh\":true");
    job410(1,200,"\"layers\"");
    job410(3,200,"image/png");
    char *start=strstr((char*)result410,"\r\n\r\n");assert(start && !memcmp(start+4,"\211PNG\r\n\032\n\0\0\0\0",12));
    puts("expired_grace_reopens_worker_and_exact_image_bytes");
    int passes=atomic_load(&gcode_scan_passes);
    atomic_store(&gcode_read_hold,1);
    job410(0,200,"\"adaptive_mesh\":true");
    job410(1,200,"\"layers\"");
    assert(atomic_load(&gcode_scan_passes)==passes);
    puts("validated_hits_bypass_hold_without_scan");
    assert(!fclose(example410(path,1)));
    job410(0,503,"homing");
    struct stat now;assert(!stat(path,&now));
    gcode_scan_expect check;
    assert(!analysis_cached_scan(path,&now,&check));
    puts("changed_stamp_rejects_old_start_cache");
    /* Hold after the worker enters the real 20 MiB scan. Wait for its pause,
       then model the start worker taking priority over a paused read. */
    atomic_store(&gcode_read_hold,0);
    atomic_store(&lines_before_hold,10);
    int pair[2];assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    assert(analysis_start(pair[0],0,file410,strlen(file410)));

    for(int i=0;i<2000 && !atomic_load(&analysis_paused);++i)
        nanosleep(&(struct timespec){0,1000000L},NULL);
    assert(atomic_load(&analysis_paused)==1 && atomic_load(&lines_before_hold)==0 && atomic_load(&gcode_scan_passes)>passes);
    atomic_store(&analysis_preparing,1);
    reply410(pair[1],503,"homing");
    check_idle_worker();
    assert(layer_path_stats.read_stopped==1 && !analysis_cached_scan(path,&now,&check));
    puts("start_preempts_pending_pause_no_partial_cache");
    atomic_store(&analysis_preparing,0);
    assert(!gcode_read_hold_now(NULL,NULL));
    job410(0,200,"\"adaptive_mesh\":true");
    assert(analysis_cached_scan(path,&now,&check) && check.adaptive==1 && check.tool_count==2);
    puts("full_rescan_publishes_last_tool_and_mesh");
    static mqtt_client m;
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    health_response(pair[0],&m);
    close(pair[0]);reply410(pair[1],200,"\"analysis_paused\":1");
    assert(strstr((char*)result410,"\"analysis_resumed\":0") && strstr((char*)result410,"\"thumbnail_alloc_failed\":0"));
    assert(strstr((char*)result410,"\"gcode_read_blocked\":4") && strstr((char*)result410,"\"gcode_read_stopped\":1"));
    puts("health_records_actual_worker_outcomes");
    assert(!unlink(path) && !rmdir(dir));
    return 0;
}
