/* Synthetic completed job, no printer, TCP listener or real recording. */
#define main cc2_main_original
#define CC2_TIMELAPSE_ROOT "fixture-opt"
#define socket no_network_socket
#include "../src/main.c"
#undef socket
#undef main
#include <assert.h>

int no_network_socket(int domain,int type,int protocol) {
    (void)domain;(void)type;(void)protocol;
    abort(); /* The local route must never retry over HTTP. */
}

#define VIDEO "video/Box A+B.mp4"
#define FILE_PATH CC2_TIMELAPSE_ROOT "/usr/" VIDEO
#define SIZE_TEXT "1356409"
static unsigned char movie[1356409],reply[sizeof(movie)+2048];
static char history[2048];
static mqtt_client printer;
static int cases;

static void put32(size_t at,uint32_t value) {
    uint32_t be=htonl(value);
    memcpy(movie+at,&be,sizeof(be));
}

static void fixture(const char *url,const char *size,int state,int ready,int duplicate) {
    char item[768];
    int n=snprintf(item,sizeof(item),
        "{\"task_id\":\"job-1\",\"task_status\":%d,\"time_lapse_video_status\":%d,"
        "\"time_lapse_video_url\":\"%s\",\"time_lapse_video_size\":%s}",state,ready,url,size);
    assert(n>0 && (size_t)n<sizeof(item));
    n=snprintf(history,sizeof(history),"{\"result\":{\"history_task_list\":[%s%s%s]}}",
               item,duplicate?",":"",duplicate?item:"");
    assert(n>0 && (size_t)n<sizeof(history));
    memset(&printer,0,sizeof(printer));
    printer.connected=printer.registered=printer.have_machine_status=printer.machine_status=1;
    printer.history_received=printer.last_message=time(NULL);
    printer.history=history;printer.history_len=(size_t)n;
    strcpy(printer.password,"mock-only");
}

static void save_movie(size_t bytes) {
    FILE *f=fopen(FILE_PATH,"wb");
    assert(f && fwrite(movie,1,bytes,f)==bytes && !fclose(f));
}

/* Drive the production handler, detached worker, shared capacity counter and
 * actual response over a socket pair. No file path comes from the caller. */
static void expect(const char *query,int status) {
    int pair[2],before=atomic_load(&active_downloads);
    assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
    struct timeval limit={5,0};
    assert(!setsockopt(pair[1],SOL_SOCKET,SO_RCVTIMEO,&limit,sizeof(limit)));
    if(!timelapse_download_start(pair[0],&printer,query))close(pair[0]);
    size_t used=0;
    for(;;) {
        assert(used<sizeof(reply)-1);
        ssize_t got=read(pair[1],reply+used,sizeof(reply)-1-used);
        if(got<0 && errno==EINTR)continue;
        assert(got>=0);
        if(!got)break;
        used+=(size_t)got;
    }
    close(pair[1]);
    for(int i=0;i<2000 && atomic_load(&active_downloads)!=before;i++) {
        struct timespec delay={0,1000000};nanosleep(&delay,NULL);
    }
    assert(atomic_load(&active_downloads)==before);
    reply[used]=0;
    char *head=(char *)reply,*body=strstr(head,"\r\n\r\n");
    int actual=0;
    assert(body && sscanf(head,"HTTP/1.1 %d",&actual)==1);
    if(actual!=status)fprintf(stderr,"case %d: expected %d, received %d\n",cases+1,status,actual);
    assert(actual==status);
    *body=0;body+=4;
    assert(!strstr(head,"mock-only"));
    if(status==200) {
        assert(strstr(head,"Content-Length: " SIZE_TEXT "\r\n") && strstr(head,"Content-Type: video/mp4\r\n"));
        assert(strstr(head,"filename*=UTF-8''Box%20A%2BB.mp4") && !strstr(head,"Transfer-Encoding"));
        assert(used-(size_t)(body-head)==sizeof(movie) && !memcmp(movie,body,sizeof(movie)));
    } else {
        assert(strstr(head,"application/json") && !strstr(head,"video/mp4") && !strstr(body,"mock-only"));
    }
    cases++;
}

#define CHECK(status) expect("task=job-1",status)
#define READY() fixture(VIDEO,SIZE_TEXT,1,2,0)

int main(void) {
    char tmp[]="cc2-local-video-XXXXXX";
    int cwd=open(".",O_RDONLY|O_DIRECTORY);
    assert(cwd>=0 && mkdtemp(tmp) && !chdir(tmp));
    assert(!mkdir("fixture-opt",0700) && !mkdir("fixture-opt/usr",0700) && !mkdir("fixture-opt/usr/video",0700));
    for(size_t i=0;i<sizeof(movie);i++)movie[i]=(unsigned char)(i*19+3);
    put32(0,24);memcpy(movie+4,"ftyp",4);
    put32(24,8);memcpy(movie+28,"free",4);
    put32(32,sizeof(movie)-64);memcpy(movie+36,"mdat",4);
    size_t tail=sizeof(movie)-32;
    put32(tail,32);memcpy(movie+tail+4,"moov",4);
    save_movie(sizeof(movie));
    READY(); CHECK(200);
    fixture(VIDEO,"\"1356409\"",1,2,0);CHECK(200);
    fixture(VIDEO,"1356409.7",1,2,0);CHECK(409);
    fixture(VIDEO,"0",1,2,0);CHECK(409);
    fixture(VIDEO,"9223372036854775808",1,2,0);CHECK(409);
    fixture(VIDEO,"1356408",1,2,0);CHECK(409);
    fixture(VIDEO,SIZE_TEXT,4,2,0);CHECK(409);
    fixture(VIDEO,SIZE_TEXT,1,3,0);CHECK(409);
    fixture(VIDEO,SIZE_TEXT,1,2,1);CHECK(404);
    fixture("video/sub/Box A+B.mp4",SIZE_TEXT,1,2,0);CHECK(409);
    fixture("other/Box A+B.mp4",SIZE_TEXT,1,2,0);CHECK(409);
    READY();expect("task=job-1&path=video/file.mp4",400);
    READY();printer.last_message-=16;CHECK(409);
    READY();printer.machine_status=2;CHECK(409);
    READY();printer.registered=0;CHECK(409);
    READY();printer.password[0]=0;CHECK(503);
    READY();printer.history_error=-1;CHECK(409);
    READY();printer.timelapse_requested=time(NULL);CHECK(409);
    READY();printer.history_delete_requested=time(NULL);CHECK(409);
    READY();atomic_store(&active_downloads,2);CHECK(503);atomic_store(&active_downloads,0);

    save_movie(sizeof(movie)-1);CHECK(409);
    put32(tail,33);save_movie(sizeof(movie));CHECK(409);
    put32(tail,32);memcpy(movie+tail+4,"free",4);save_movie(sizeof(movie));CHECK(409);
    memcpy(movie+tail+4,"moov",4);
    put32(32,1);put32(40,0);put32(44,sizeof(movie)-64);
    save_movie(sizeof(movie));CHECK(200);
    assert(!link(FILE_PATH,"extra-link"));CHECK(409);assert(!unlink("extra-link"));
    assert(!rename(FILE_PATH,"moved.mp4"));CHECK(409);
    assert(!symlink("../../../moved.mp4",FILE_PATH));CHECK(409);assert(!unlink(FILE_PATH));
    assert(!mkfifo(FILE_PATH,0600));CHECK(409);assert(!unlink(FILE_PATH));
    assert(!rename("moved.mp4",FILE_PATH));
    assert(!rename("fixture-opt/usr/video","hidden"));
    assert(!symlink("../../hidden","fixture-opt/usr/video"));CHECK(409);
    assert(!unlink("fixture-opt/usr/video") && !unlink("hidden/Box A+B.mp4") && !rmdir("hidden"));
    assert(!rmdir("fixture-opt/usr") && !rmdir("fixture-opt"));
    assert(!fchdir(cwd));close(cwd);assert(!rmdir(tmp));
    printf("LOCAL_TIMELAPSE_OK cases=%d bytes=%zu\n",cases,sizeof(movie));
    return 0;
}
