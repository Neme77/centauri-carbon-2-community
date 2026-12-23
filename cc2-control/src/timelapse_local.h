/* The camera writes completed movies to /opt/usr/video. Pin every directory
 * with the same openat walk as G-code downloads. Only the test fixture changes
 * the starting directory. The request never supplies a path. */
#ifndef CC2_TIMELAPSE_ROOT
#define CC2_TIMELAPSE_ROOT "/opt"
#endif

static int timelapse_idle(const mqtt_client *m) {
    time_t now=time(NULL);
    return m->connected && m->registered && m->have_machine_status &&
           mqtt_effective_status(m)==1 && mqtt_recent(m->last_message,now) &&
           m->history_received>0 && m->history_received<=now && !m->history_error &&
           !m->history_refresh_due && !m->timelapse_requested && !m->timelapse_rendering &&
           !(m->history_requested && now-m->history_requested<10) &&
           !(m->history_delete_requested && now-m->history_delete_requested<10);
}

/* Check the same outer boxes as the History page before sending HTTP 200.
 * Skip media by offset, including moov-at-end movies. No codec work here. */
static int timelapse_boxes(int fd,off_t size) {
    int format=0,movie=0,media=0;
    off_t pos=0;
    for(unsigned count=0;pos<size && count<4096;count++) {
        unsigned char h[16];
        size_t want=size-pos<16?(size_t)(size-pos):16;
        if(want<8)return 0;
        ssize_t got;
        do { got=pread(fd,h,want,pos); } while(got<0 && errno==EINTR);
        if(got!=(ssize_t)want)return 0;
        uint64_t length=0,header=8;
        for(int i=0;i<4;i++)length=length*256+h[i];
        if(length==1) {
            if(want<16)return 0;
            header=16;length=0;
            for(int i=8;i<16;i++)length=length*256+h[i];
        } else if(!length)length=(uint64_t)(size-pos);
        if(length<header || length>(uint64_t)(size-pos))return 0;
        if(!memcmp(h+4,"ftyp",4) && length>=header+8)format=1;
        if(!memcmp(h+4,"moov",4) && length>header+8)movie=1;
        if(!memcmp(h+4,"mdat",4) && length>header)media=1;
        pos+=(off_t)length;
    }
    return pos==size && format && movie && media;
}

static void timelapse_send_local(const timelapse_download *job) {
    struct stat st;
    int file=download_open(CC2_TIMELAPSE_ROOT,job->relative,&st);
    if(file<0 || st.st_nlink!=1 || st.st_size!=job->local_size || !timelapse_boxes(file,st.st_size)) {
        if(file>=0)close(file);
        const char *error="{\"error\":\"Stored time-lapse unavailable or incomplete\"}\n";
        respond(job->client,409,"Conflict","application/json",error,strlen(error));
        return;
    }
    char header[1024],buffer[16384];
    int n=snprintf(header,sizeof(header),
        "HTTP/1.1 200 OK\r\nContent-Type: video/mp4\r\nContent-Length: %lld\r\n"
        "Content-Disposition: attachment; filename=\"timelapse.mp4\"; filename*=UTF-8''%s\r\n"
        "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n",
        (long long)st.st_size,job->name);
    struct timespec start,now;
    if(n>0 && (size_t)n<sizeof(header) && !clock_gettime(CLOCK_MONOTONIC,&start) &&
       !send_all(job->client,header,(size_t)n)) {
        off_t left=st.st_size;
        while(left>0) {
            if(clock_gettime(CLOCK_MONOTONIC,&now) || now.tv_sec-start.tv_sec>=900)break;
            size_t want=left<(off_t)sizeof(buffer)?(size_t)left:sizeof(buffer);
            ssize_t got=read(file,buffer,want);
            if(got<0 && errno==EINTR)continue;
            if(got<=0 || send_all(job->client,buffer,(size_t)got))break;
            left-=got;
        }
    }
    close(file);
}
