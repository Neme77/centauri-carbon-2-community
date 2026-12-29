/* The stock plate writer can preserve 0777. Never admit that mode to a
 * reset. Only a separate, authenticated operation may tighten permissions
 * on the exact file inspected by CHECK. No path or mode comes from HTTP. */
#ifndef NCAL_STOCK_PATH
#define NCAL_STOCK_PATH "/opt/usr/cfg/autosave.cfg"
#endif

static int ncal_same_file(const struct stat *a,const struct stat *b,mode_t mode) {
    return S_ISREG(b->st_mode)&&(b->st_mode&07777)==mode&&b->st_nlink==1&&
        b->st_uid==geteuid()&&b->st_gid==getegid()&&
        a->st_dev==b->st_dev&&a->st_ino==b->st_ino&&a->st_size==b->st_size&&
        a->st_mtim.tv_sec==b->st_mtim.tv_sec&&a->st_mtim.tv_nsec==b->st_mtim.tv_nsec&&
        (mode==0644||(a->st_ctim.tv_sec==b->st_ctim.tv_sec&&a->st_ctim.tv_nsec==b->st_ctim.tv_nsec));
}

/* Bound each read by the size of the original regular file. Reject a
 * replacement, a stale open descriptor, a short read or any extra bytes. */
static int ncal_mode_read(int file,const struct stat *id,mode_t mode,char *buf,char digest[65]) {
    struct stat s;
    if(fstat(file,&s)||!ncal_same_file(id,&s,mode)||lseek(file,0,SEEK_SET)!=0)return 0;
    size_t n=(size_t)id->st_size,off=0;
    while(off<n){
        ssize_t got=read(file,buf+off,n-off);
        if(got<0&&errno==EINTR)continue;
        if(got<=0)return 0;
        off+=(size_t)got;
    }
    if(read(file,buf+n,1)!=0||fstat(file,&s)||!ncal_same_file(id,&s,mode)||
       lstat(printer_autosave_path,&s)||!ncal_same_file(id,&s,mode))return 0;
    buf[n]=0;
    ncal_digest(buf,n,digest);
    return 1;
}

static int ncal_mode_backup(const char *path,const char *data,size_t n,int create) {
    struct stat st;
    if(create&&ncal_missing(path)){
        struct statvfs space;
        if(statvfs(printer_autosave_path,&space)||!space.f_frsize||
           space.f_bavail<=(32u*1024u*1024u+n)/space.f_frsize||
           !bk_write_new(path,data,n))return 0;
    }
    return !lstat(path,&st)&&S_ISREG(st.st_mode)&&(st.st_mode&07777)==0600&&
        st.st_uid==geteuid()&&st.st_gid==getegid()&&st.st_nlink==1&&
        ncal_still(path,data,n)&&bk_sync_parent(path);
}

static void ncal_permissions(int fd,const mqtt_client *mqtt,console_state *console,int repair,
                             const struct stat *id,const char *tmp,const char *stage,const char *prev) {
    const char *path=printer_autosave_path;
    const char *error="Unsafe or changed native file. Check permissions again";
    int file=-1;
    char *data=NULL,hash[65],backup[PATH_MAX_LOCAL],parent[PATH_MAX_LOCAL],response[256];
    if(strcmp(path,NCAL_STOCK_PATH)||!ncal_same_file(id,id,0777)||
       id->st_size<=0||id->st_size>AUTOSAVE_FILE_MAX||
       (repair&&!ncal_same_file(&ncal_plan.identity,id,0777)))goto out;
    size_t n=(size_t)id->st_size;
    data=malloc(n+1);
    file=open(path,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if(!data||file<0||!ncal_mode_read(file,id,0777,data,hash))goto out;
    ncal_sections sections;
    if(!ncal_scan(data,n,&sections)){
        error="Unsupported native calibration layout. Permissions unchanged";goto out;
    }
    if(!repair){
        if(!idle_restart_ready(mqtt,console)||!ncal_ready(mqtt,console)||
           !ncal_issue(hash,NULL,id))goto out;
        snprintf(response,sizeof(response),
                 "{\"native\":1,\"mode_repair\":true,\"token\":\"%s\",\"sha256\":\"%s\"}",
                 ncal_plan.token,hash);
        error=NULL;
        goto out;
    }
    if(strcmp(hash,ncal_plan.hash)||!ncal_ready(mqtt,console))goto out;
    /* A distinct, private, content-addressed copy. Never replace the
     * calibration undo record or overwrite an existing backup. */
    int count=snprintf(backup,sizeof(backup),"%s.cc2-mode-%s",path,hash);
    if(count<=0||(size_t)count>=sizeof(backup)||!bk_parent(path,parent,sizeof(parent)))goto out;
    error="Cannot verify the private permissions backup. Permissions unchanged";
    if(!ncal_mode_backup(backup,data,n,1))goto out;
    error="Native file or printer state changed. Permissions unchanged";
    if(!idle_restart_ready(mqtt,console)||!ncal_ready(mqtt,console)||
       !ncal_missing(tmp)||!ncal_missing(stage)||!bk_safe_file(prev,1)||
       !bk_parent(path,parent,sizeof(parent))||!ncal_mode_backup(backup,data,n,0)||
       !ncal_mode_read(file,id,0777,data,hash)||strcmp(hash,ncal_plan.hash))goto out;
    /* No path-based chmod, rename, configuration rewrite or reboot. */
    error="Unable to confirm permission repair. Keep the backup and check before continuing";
    if(fchmod(file,0644)||fsync(file)||!ncal_mode_read(file,id,0644,data,hash)||
       strcmp(hash,ncal_plan.hash)||!ncal_mode_backup(backup,data,n,0))goto out;
    snprintf(response,sizeof(response),
             "{\"native\":1,\"permissions_repaired\":true,\"backup_verified\":true,\"sha256\":\"%s\"}",hash);
    error=NULL;
out:
    if(file>=0&&close(file)&&!error)error="Native file close failed. Verify the outcome";
    free(data);
    if(error){ncal_plan.expires=0;plates_fail(fd,409,error);}
    else plates_reply(fd,200,response);
}
