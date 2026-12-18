/* Ordinary restarts have no path through the M112 latch. All state belongs to
 * the HTTP loop and dies with this process. No job is scheduled by arming. */
static struct {
    char token[33];
    long long expires, launch_limit;
    const mqtt_client *mqtt;
} idle_restart;

/* Fresh native query in addition to the cached MQTT and UDS views. */
static int idle_restart_snapshot(void) {
    return installer_native_observation(0,1)==0;
}

static int idle_restart_local(const mqtt_client *m,console_state *console) {
    double v,hotend,bed;
    return m && console && !recovery_available() && !maintenance_barrier_active() &&
        !rfid.child && !rfid_native_job.child && !queue.active_id && !usb_start_active() &&
        monotonic_ms()>=analysis_start_until && !atomic_load(&upload_busy) &&
        !atomic_load(&active_downloads) && !backup_pending.upload && !backup_pending.preview &&
        !z_offset_pending && runout.x.fd<0 && !plates_late_active() &&
        !screws_soak_active() && !control_screws_session_active() &&
        rfid_printer_idle_limit(m,console,15) &&
        uds_value(&telemetry,U_LIVE_SPEED,&v) && isfinite(v) && fabs(v)<=1e-9 &&
        uds_value(&telemetry,U_ET,&hotend) && hotend>0 &&
        uds_value(&telemetry,U_BT,&bed) && bed>0;
}

static int idle_restart_ready(const mqtt_client *m,console_state *console) {
    return idle_restart_local(m,console) && !rn_blocks() && idle_restart_snapshot() &&
        idle_restart_local(m,console);
}

/* Re-evaluate conditions just before the existing launcher. A refusal drops
 * this request permanently, including on loss of the native connection. */
static int idle_restart_guard(void) {
    int ready=idle_restart.launch_limit>monotonic_ms() &&
        idle_restart_ready(idle_restart.mqtt,recovery_console) &&
        idle_restart.launch_limit>monotonic_ms();
    idle_restart.launch_limit=0;
    idle_restart.mqtt=NULL;
    return ready;
}

static int idle_restart_nonce(char token[33]) {
    static const char digits[]="0123456789abcdef";
    unsigned char raw[16];
    int fd=open("/dev/urandom",O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0)return 0;
    ssize_t n=read(fd,raw,sizeof(raw));
    close(fd);
    if(n!=(ssize_t)sizeof(raw))return 0;
    for(size_t i=0;i<sizeof(raw);i++){
        token[2*i]=digits[raw[i]>>4];token[2*i+1]=digits[raw[i]&15];
    }
    token[32]=0;
    return 1;
}

static void idle_restart_response(int fd,const mqtt_client *m,console_state *console,
                                  const char *body,size_t length) {
    static const char arm[]="ARM_IDLE_REBOOT",prefix[]="REBOOT_IDLE:";
    int prepare=length==sizeof(arm)-1&&!memcmp(body,arm,length);
    int confirm=length==sizeof(prefix)-1+32&&!memcmp(body,prefix,sizeof(prefix)-1)&&
        idle_restart.expires>monotonic_ms()&&!memcmp(body+sizeof(prefix)-1,idle_restart.token,32);
    long long until=idle_restart.expires;
    idle_restart.expires=0;
    memset(idle_restart.token,0,sizeof(idle_restart.token));
    if(!prepare&&!confirm){
        plates_fail(fd,409,"Missing or expired idle restart confirmation");return;
    }
    if(reboot_pending||!idle_restart_ready(m,console)){
        plates_fail(fd,409,"Idle restart requires a cold, stationary printer and no pending operation");return;
    }
    if(prepare){
        char text[96];
        if(!idle_restart_nonce(idle_restart.token)){
            plates_fail(fd,503,"Unable to arm idle restart");return;
        }
        idle_restart.expires=monotonic_ms()+30000;
        int n=snprintf(text,sizeof(text),"{\"token\":\"%s\",\"expires_in\":30}\n",idle_restart.token);
        respond(fd,200,"OK","application/json; charset=utf-8",text,(size_t)n);
        return;
    }
    if(monotonic_ms()>=until){
        plates_fail(fd,409,"Expired idle restart confirmation");return;
    }
    idle_restart.mqtt=m;
    idle_restart.launch_limit=monotonic_ms()+6000;
    reboot_guard=idle_restart_guard;
    reboot_pending=1;reboot_launched=0;reboot_due=recovery_clock()+2;reboot_error="none";
    const char *reply="{\"accepted\":true,\"reboot_pending\":true}\n";
    respond(fd,202,"Accepted","application/json; charset=utf-8",reply,strlen(reply));
}
