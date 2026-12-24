/* The library belongs to this single event loop. Never change the native mesh,
 * send G-code or clear the in-use Z offset as a side effect of a library reset. */
static struct {
    char token[33], digest[65];
    long long expires;
} plate_reset;

static int plate_reset_ready(const mqtt_client *mqtt, console_state *console) {
    return plates_available && !backup_pending.expires && bk_ready(mqtt,console) &&
        !plates_late.state && !plates_late_active() && plates_late.q.fd<0 &&
        plates_blends.x.fd<0 && !plates_pending_stage;
}

/* Refuse divergent memory and disk, unsafe links, unrecognised encodings and
 * external changes. Never export a partial reconstruction of a damaged file. */
static char *plate_reset_snapshot(size_t *size, char digest[65]) {
    char parent[PATH_MAX_LOCAL];
    if(!bk_parent(plates_path,parent,sizeof(parent)) || !bk_safe_file(plates_path,0))return NULL;
    int missing;
    char *file=bk_read(plates_path,PLATES_FILE_MAX,size,&missing);
    if(!file)return NULL;
    size_t n=0;
    char *live=plates_encode(&plates,&n);
    int same=live && n==*size && !memcmp(file,live,n);
    free(live);
    if(!same){free(file);return NULL;}
    sha256_state state;
    sha256_init(&state);
    sha256_update(&state,(const unsigned char *)file,n);
    sha256_hex(&state,digest);
    return file;
}

/* The first line is an ephemeral, single-use confirmation. Everything after
 * it is a standard backup that the existing selective restore can read. */
static void plate_reset_export(int fd,const char *file,size_t size,const char digest[65]) {
    unsigned char random[16];
    int entropy=open("/dev/urandom",O_RDONLY);
    ssize_t got=entropy>=0?read(entropy,random,sizeof(random)):-1;
    if(entropy>=0)close(entropy);
    if(got!=(ssize_t)sizeof(random)){plates_fail(fd,503,"No reset session");return;}
    char *data=malloc(size+512), *reply=malloc(size+768);
    backup_data *check=calloc(1,sizeof(*check));
    if(!data || !reply || !check)goto fail;
    int n=snprintf(data,size+512,"{\"model\":\"CC2\",\"firmware\":\"" CC2_COMMUNITY_FIRMWARE_VERSION
        "\",\"version\":\"" CC2_CONTROL_VERSION "\",\"created\":%lld,\"sections\":{\"plates\":%.*s}}",
        (long long)time(NULL),(int)size,file);
    if(n<=0 || (size_t)n>=size+512)goto fail;
    int written=snprintf(reply+33,size+735,"{\"format\":\"cc2-control-backup\",\"schema\":1,"
        "\"crc32\":\"%08x\",\"data\":%s}\n",bk_crc(data,(size_t)n),data);
    if(written<=0 || (size_t)written>=size+735 || !bk_parse(reply+33,(size_t)written,check) ||
       check->sections!=BK_PLATES)goto fail;
    for(int i=0;i<16;i++)snprintf(plate_reset.token+2*i,3,"%02x",random[i]);
    memcpy(plate_reset.digest,digest,65);
    plate_reset.expires=monotonic_ms()+180000;
    memcpy(reply,plate_reset.token,32);
    reply[32]='\n';
    respond(fd,200,"OK","application/octet-stream",reply,(size_t)written+33);
    free(data);free(reply);free(check);
    return;
fail:
    free(data);free(reply);free(check);
    plates_fail(fd,503,"Plate backup verification failed");
}

static void plate_reset_forget(void) {
    memset(&plates,0,sizeof(plates));
    memset(&plates_undo,0,sizeof(plates_undo));
    memset(&plates_cal,0,sizeof(plates_cal));
    plates_cal.result=plates_cal.error="";
    memset(&plates_blends,0,sizeof(plates_blends));
    plates_blends.x.fd=-1;
    plates_blends.state="off";
    memset(&plates_late,0,sizeof(plates_late));
    plates_late.x.fd=plates_late.q.fd=-1;
    plates_late.source=plates_late_result=plates_result=plates_error="";
    plates_auto.phase=0;plates_auto.result="";
    plates_dialog_ms=-1;
    plates_z_valid=plates_z_service_known=plates_attempt_service_known=0;
    plates_z_applied=plates_attempt_z=0;
    plates_attempt_id[0]=plates_previous_current[0]=0;
    plates_next_tick_ms=plates_attempts=0;
    plates_available=1;
}

static void plate_reset_response(int fd,int preview,const char *request,const char *body,size_t length,
                                 const mqtt_client *mqtt,console_state *console) {
    bk_tick();
    if(!app_update_authorized(request,mqtt)){plates_fail(fd,401,"LAN code confirmation required");return;}
    int valid=preview ? length==0 : length==38 && !memcmp(body,"RESET ",6) &&
        plate_reset.expires>monotonic_ms() && !memcmp(body+6,plate_reset.token,32);
    if(!valid){plates_fail(fd,409,"Missing or expired plate backup");return;}
    plate_reset.expires=0;
    if(!plate_reset_ready(mqtt,console)){plates_fail(fd,409,"Plate reset requires an idle cold printer");return;}
    char digest[65];
    size_t size=0;
    char *file=plate_reset_snapshot(&size,digest);
    if(!file){plates_fail(fd,409,"Plate library unavailable or changed");return;}
    if(preview){plate_reset_export(fd,file,size,digest);free(file);return;}
    free(file);
    if(strcmp(digest,plate_reset.digest) || !plate_reset_ready(mqtt,console) || !bk_safe_file(plates_path,0)){
        plates_fail(fd,409,"Library or printer changed after backup");return;
    }
    if(unlink(plates_path)){plates_fail(fd,503,"Could not remove plate library");return;}
    /* Keep memory consistent even when persisting the directory entry fails. */
    plate_reset_forget();
    if(!bk_sync_parent(plates_path)){
        plates_fail(fd,503,"Library removed, persistence uncertain. Keep the backup and verify after restart");return;
    }
    plates_reply(fd,200,"{\"reset\":true,\"manual_restart_recommended\":true}");
}
