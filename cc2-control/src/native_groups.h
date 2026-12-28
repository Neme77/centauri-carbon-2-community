/* Native SAVE_CONFIG maintenance, separate from the Community library.
 * No caller-supplied paths, sections, file bytes or printer commands. */
typedef struct { size_t lo[5], hi[5]; unsigned present; } ncal_sections;
static const char *const ncal_heads[5]={
    "[bed_mesh default]","[bed_mesh default1]","[bed_mesh ADAPTIVE]",
    "[input_shaper]","[z_compensation]"
};
static struct {
    char token[33],hash[65],prior[65];
    long long expires;
    int repair;
    struct stat identity;
} ncal_plan;
static void ncal_digest(const char *text,size_t n,char hash[65]) {
    sha256_state s;
    sha256_init(&s);
    sha256_update(&s,(const unsigned char *)text,n);
    sha256_hex(&s,hash);
}
static int ncal_fields(const char *s,size_t pos,size_t end,int group) {
    static const char *const keys[]={"shaper_type_x","shaper_freq_x","shaper_type_y","shaper_freq_y",
        "nozzle_calibrate_start","nozzle_calibrate_diff","nozzle_calibrate_datas"};
    int seen=0;
    for(pos=autosave_line_end(s,end,pos)+1;pos<end;){
        size_t eol=autosave_line_end(s,end,pos);
        const char *line=s+pos+4;
        int i=group==3?0:4,limit=group==3?4:7;
        for(;i<limit;i++){
            size_t k=strlen(keys[i]);
            if((size_t)(s+eol-line)>k+3 && !memcmp(line,keys[i],k) && !memcmp(line+k," = ",3))break;
        }
        if(i==limit || (seen&(1<<i)))return 0;
        seen|=1<<i;
        const char *v=line+strlen(keys[i])+3;
        size_t n=(size_t)(s+eol-v);
        if(group==3){
            if(i%2){
                double f;
                if(!autosave_number(v,n,&f)||f<=0||f>1000)return 0;
            }else if(!n||n>32||strspn(v,"abcdefghijklmnopqrstuvwxyz0123456789_")!=n)return 0;
        }
        pos=eol+1;
    }
    if(group==3)return seen==3||seen==12||seen==15;
    nx_table table; int found; size_t lo,hi;
    return seen==112&&nx_autosave(s,strlen(s),&table,&lo,&hi,&found)==1&&found&&table.known&&hi==end;
}
/* Do not treat unknown keys, duplicate sections, malformed headers or
 * continuations as data we can discard. Preserve all separators verbatim. */
static int ncal_scan(const char *s,size_t n,ncal_sections *out) {
    memset(out,0,sizeof(*out));
    if(!n||n>AUTOSAVE_FILE_MAX||s[n-1]!='\n'||memchr(s,0,n)||memchr(s,'\r',n))return 0;
    const char *mark=strstr(s,AUTOSAVE_MARKER);
    if(!mark||(mark!=s&&mark[-1]!='\n')||strstr(mark+1,AUTOSAVE_MARKER))return 0;
    size_t pos=(size_t)(mark-s)+strlen(AUTOSAVE_MARKER);
    if(s[pos]!='\n')return 0;
    int group=-1,ended=0;
    for(pos++;pos<n;){
        size_t e=autosave_line_end(s,n,pos),ll=e-pos;
        const char *line=s+pos;
        if(!ll||(ll==3&&!memcmp(line,"#*#",3))){
            if(group>=0)ended=1;
        }else{
            if(ll<5||memcmp(line,"#*# ",4)||isspace((unsigned char)line[4]))return 0;
            if(line[4]=='['){
                if(ll<7||line[ll-1]!=']'||memchr(line+5,']',ll-6)||memchr(line+5,'[',ll-6))return 0;
                group=-1;
                ended=0;
                char norm[96]; size_t q=0;
                for(size_t i=5;i<ll-1;i++){
                    if(isspace((unsigned char)line[i]))continue;
                    if(q>=sizeof(norm)-1)return 0;
                    norm[q++]=(char)tolower((unsigned char)line[i]);
                }
                norm[q]=0;
                static const char *const names[]={"bed_meshdefault","bed_meshdefault1","bed_meshadaptive","input_shaper","z_compensation"};
                for(int i=0;i<5;i++)if(!strcmp(norm,names[i])){
                    if(ll!=4+strlen(ncal_heads[i])||memcmp(line+4,ncal_heads[i],ll-4)||(out->present&(1u<<i)))return 0;
                    group=i;
                    out->lo[i]=pos;
                    out->present|=1u<<i;
                }
            }else if(group>=0 && ended)return 0;
            if(group>=0)out->hi[group]=e+1;
        }
        pos=e+1;
    }
    for(int i=0;i<5;i++)if(out->present&(1u<<i)){
        if(i<3){
            plate_mesh mesh; int unknown;
            if(!autosave_mesh(s,out->lo[i],out->hi[i],&mesh,&unknown)||unknown)return 0;
        }else if(!ncal_fields(s,out->lo[i],out->hi[i],i))return 0;
    }
    return 1;
}
static char *ncal_strip(const char *s,size_t n,const ncal_sections *map,unsigned mask,size_t *len) {
    if(!mask||(mask&~map->present))return NULL;
    char *result=malloc(n+1);
    if(!result)return NULL;
    size_t q=0;
    for(size_t p=0;p<n;){
        int skip=0;
        for(int i=0;i<5;i++)if((mask&(1u<<i))&&map->lo[i]==p){p=map->hi[i];skip=1;break;}
        if(!skip)result[q++]=s[p++];
    }
    result[q]=0;
    ncal_sections verify;
    if(!ncal_scan(result,q,&verify)||verify.present!=(map->present&~mask)){free(result);return NULL;}
    *len=q;
    return result;
}
static int ncal_missing(const char *p) {
    struct stat st;
    return lstat(p,&st)<0 && errno==ENOENT;
}
static int ncal_still(const char *path,const char *original,size_t n) {
    if(!original)return ncal_missing(path);
    size_t m=0; int missing;
    if(!bk_safe_file(path,0))return 0;
    char *s=bk_read(path,AUTOSAVE_FILE_MAX+67,&m,&missing);
    int ok=s&&m==n&&!memcmp(s,original,m);
    free(s);return ok;
}
static int ncal_ready(const mqtt_client *mqtt,console_state *console) {
    return !ncal_wait&&idle_restart_local(mqtt,console)&&idle_restart.launch_limit<=monotonic_ms()&&
        plate_reset_ready(mqtt,console)&&!plates.current[0]&&!pending_autosave_guard()&&
        !printer_change_blocked()&&!screws_soak_active()&&!control_screws_session_active()&&
        !control_screws_heaters_off_pending()&&!reboot_pending&&!plate_reset.expires;
}
static int ncal_stage(const char *tmp,const char *s,size_t n,mode_t mode) {
    if(!bk_write_new(tmp,s,n))return 0;
    if(!ncal_still(tmp,s,n)||chmod(tmp,mode)||!bk_sync_parent(tmp)){
        bk_unlink(tmp);return 0;
    }
    return 1;
}
static int ncal_name(char path[PATH_MAX_LOCAL],const char *suffix) {
    int w=snprintf(path,PATH_MAX_LOCAL,"%s%s",printer_autosave_path,suffix);
    return w>0&&w<PATH_MAX_LOCAL;
}
/* Only a local, unchanged predecessor whose exact projection is the current
 * file is eligible. A later SAVE_CONFIG invalidates undo instead of rolling
 * back unrelated settings. The browser cannot supply a configuration file. */
static unsigned ncal_undo(const char *saved,size_t sn,const char *now,size_t n) {
    if(!saved||sn<=67||saved[2]!='\n'||saved[0]<'0'||saved[0]>'3'||!isdigit((unsigned char)saved[1]))return 0;
    unsigned mask=(unsigned)(10*(saved[0]-'0')+saved[1]-'0');
    char hash[65];ncal_digest(saved+67,sn-67,hash);
    ncal_sections m;size_t len;
    if(memcmp(hash,saved+3,64)||!ncal_scan(saved+67,sn-67,&m))return 0;
    char *copy=ncal_strip(saved+67,sn-67,&m,mask,&len);
    int ok=copy&&len==n&&!memcmp(copy,now,n);
    free(copy);return ok?mask:0;
}
/* This is the compatibility policy for the native SAVE_CONFIG schema.
 * The build identifies itself through FIRMWARE_VERSION. Authorize only
 * a qualified major/minor pair, with no suffix or alternate spelling. */
static int ncal_firmware_supported(const char *version) {
    if (!version || *version < '1' || *version > '9') return 0;
    char *end;
    unsigned long major = strtoul(version, &end, 10);
    if (*end != '.') return 0;
    const char *part = end + 1;
    if (*part < '0' || *part > '9' || (*part == '0' && part[1])) return 0;
    unsigned long minor = strtoul(part, &end, 10);
    return !*end && major == 4 && minor == 5;
}
static int ncal_issue(const char *hash,const char *prior,const struct stat *repair) {
    unsigned char r[16];
    int random=open("/dev/urandom",O_RDONLY|O_CLOEXEC);
    if(random<0)return 0;
    ssize_t got=read(random,r,sizeof(r));close(random);
    if(got!=(ssize_t)sizeof(r))return 0;
    for(int i=0;i<16;i++)snprintf(ncal_plan.token+2*i,3,"%02x",r[i]);
    memcpy(ncal_plan.hash,hash,65);
    if(prior)memcpy(ncal_plan.prior,prior,65);
    ncal_plan.repair=repair!=NULL;
    if(repair)ncal_plan.identity=*repair;
    ncal_plan.expires=monotonic_ms()+180000;
    return 1;
}

#include "native_permissions.h"

static void ncal_response(int fd,const char *request,const char *body,size_t length,
                        const mqtt_client *mqtt,console_state *console) {
    if(!app_update_authorized(request,mqtt)){plates_fail(fd,401,"LAN code confirmation required");return;}
    int check=length==5&&!memcmp(body,"CHECK",5);
    int repair=length==39&&!memcmp(body,"REPAIR ",7)&&ncal_plan.repair&&
        ncal_plan.expires>monotonic_ms()&&!memcmp(body+7,ncal_plan.token,32);
    int undo=length==40&&!memcmp(body,"UNDO! ",6);
    int confirm=length==40&&!ncal_plan.repair&&(undo||!memcmp(body,"RESET ",6))&&ncal_plan.expires>monotonic_ms()&&
        !memcmp(body+6,ncal_plan.token,32)&&isdigit((unsigned char)body[38])&&isdigit((unsigned char)body[39]);
    ncal_plan.expires=0;
    if(!check&&!confirm&&!repair){plates_fail(fd,409,"Check the native groups again");return;}
    if(!ncal_firmware_supported(CC2_COMMUNITY_FIRMWARE_VERSION)){plates_fail(fd,409,"Unsupported firmware for native calibration reset");return;}
    unsigned mask=confirm?(unsigned)((body[38]-'0')*10+body[39]-'0'):0;
    bk_tick();
    if(plate_reset.expires<=monotonic_ms())plate_reset.expires=0;
    if(!ncal_ready(mqtt,console)){plates_fail(fd,409,"Use a cold idle printer, unmount the plate and resolve pending changes");return;}
    const char *path=printer_autosave_path;
    char prev[PATH_MAX_LOCAL],tmp[PATH_MAX_LOCAL],save_tmp[PATH_MAX_LOCAL],parent[PATH_MAX_LOCAL];
    struct stat st;
    if(!ncal_name(prev,".cc2-native-prev")||!ncal_name(tmp,".cc2-new")||!ncal_name(save_tmp,".cc2-native-stage")||
       !bk_parent(path,parent,sizeof(parent))||lstat(path,&st)||st.st_gid!=getegid()||
       !ncal_missing(tmp)||!ncal_missing(save_tmp)||!bk_safe_file(prev,1)){
        plates_fail(fd,409,"Unsafe or busy native file");return;
    }
    if(repair||(check&&(st.st_mode&07777)==0777)){
        ncal_permissions(fd,mqtt,console,repair,&st,tmp,save_tmp,prev);
        return;
    }
    if(!bk_safe_file(path,0)||(st.st_mode&07777&~0644)){
        plates_fail(fd,409,"Unsafe or busy native file");return;
    }
    int missing=0;size_t n=0,sn=0,next_n=0;
    char *now=bk_read(path,AUTOSAVE_FILE_MAX,&n,&missing),*next=NULL,*record=NULL;
    char *saved=bk_read(prev,AUTOSAVE_FILE_MAX+67,&sn,&missing);
    ncal_sections map;
    char hash[65],prior[65]="";
    const char *error="Unsupported or changed native file";
    if(!now||(!saved&&!missing)||!ncal_scan(now,n,&map))goto out;
    ncal_digest(now,n,hash);
    if(saved){
        if(sn<=67)goto out;
        ncal_digest(saved,sn,prior);
        char inner[65];ncal_digest(saved+67,sn-67,inner);
        if(saved[2]!='\n'||memcmp(inner,saved+3,64))goto out;
    }
    unsigned restore=ncal_undo(saved,sn,now,n);
    if(check){
        if(!idle_restart_ready(mqtt,console)||!ncal_issue(hash,prior,NULL))goto out;
        char reply[256];
        snprintf(reply,sizeof(reply),"{\"native\":1,\"present\":%u,\"undo\":%u,\"token\":\"%s\",\"sha256\":\"%s\"}",
                 map.present,restore,ncal_plan.token,hash);
        plates_reply(fd,200,reply);error=NULL;goto out;
    }
    if(!mask||mask>31||strcmp(hash,ncal_plan.hash)||strcmp(prior,ncal_plan.prior))goto out;
    if(undo){
        if(mask!=restore)goto out;
        next_n=sn-67;
        next=malloc(next_n+1);
        if(!next)goto out;
        memcpy(next,saved+67,next_n+1);
    }else{
        next=ncal_strip(now,n,&map,mask,&next_n);
        if(!next)goto out;
        record=malloc(n+68);
        if(!record)goto out;
        snprintf(record,68,"%02u\n%s",mask,hash);
        memcpy(record+67,now,n+1);
    }
    error="No change confirmed. Check the native backup and file";
    if(!ncal_stage(tmp,next,next_n,st.st_mode&0777))goto out;
    if(!undo&&!ncal_stage(save_tmp,record,n+67,0600))goto clean;
    if(!ncal_ready(mqtt,console)||!ncal_still(path,now,n)||!ncal_still(prev,saved,sn))goto clean;
    if(!idle_restart_ready(mqtt,console))goto clean;
    if(!ncal_ready(mqtt,console)||!ncal_still(tmp,next,next_n)||!ncal_still(path,now,n))goto clean;
    if(!bk_write_new(ncal_session,hash,64))goto clean;
    if(!undo&&(!ncal_still(prev,saved,sn)||rename(save_tmp,prev)||!bk_sync_parent(prev))){
        bk_unlink(ncal_session);
        goto clean;
    }
    if(!ncal_still(path,now,n)||!ncal_still(prev,undo?saved:record,undo?sn:n+67)||rename(tmp,path)){
        bk_unlink(ncal_session);
        goto clean;
    }
    ncal_wait=1;
    error="Check persistence after manual restart. Do not retry";
    if(!bk_sync_parent(path)||!ncal_still(path,next,next_n))goto out;
    error=NULL;
    plates_reply(fd,200,"{\"native\":1,\"restart_required\":true}");
    goto out;
clean:
    if(record&&ncal_still(save_tmp,record,n+67))bk_unlink(save_tmp);
    if(ncal_still(tmp,next,next_n))bk_unlink(tmp);
out:
    free(record);free(next);free(saved);free(now);
    if(error)plates_fail(fd,409,error);
}
