"""Exercise the actual interactive motion builder without a printer or console."""
from pathlib import Path
import subprocess
import tempfile

HARNESS = r'''
#include "control.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <time.h>

static int queries;
static const char *reply;
static mqtt_client m;
static char script[512], reason[256], body[768];
#define CHECK(x) do { if (!(x)) return __LINE__; } while(0)
static int readback(const char *request,char **out,size_t *n){
    ++queries;
    if(!reply || !strstr(request,"objects/query") || !strstr(request,"\"axis_minimum\"") ||
       !strstr(request,"\"axis_maximum\"") || !strstr(request,"\"position\"") ||
       !strstr(request,"\"live_velocity\"") || !strstr(request,"\"homed_axes\"") ||
       strstr(request,"gcode/script"))return -1;
    *n=strlen(reply);
    *out=malloc(*n+1);
    if(!*out)return -1;
    memcpy(*out,reply,*n+1);
    return 0;
}
static void setup(double z,const char *axes,const char *state,int status,int speed,const char *pos,int min,int max){
    memset(&m,0,sizeof(m));
    m.connected=m.registered=m.snapshot_len=m.have_machine_status=m.machine_status=m.have_position=1;
    m.x=m.y=100;
    m.z=z;
    strcpy(m.homed_axes,"xyz");
    m.last_message=m.motion_snapshot_at=m.motion_status_at=time(NULL);
    for(int i=0;i<3;i++)m.motion_position_at[i]=m.last_message;
    snprintf(body,sizeof(body),"{\"result\":{\"status\":{\"toolhead\":{\"homed_axes\":\"%s\","
        "\"position\":%s,\"axis_minimum\":[0,0,%d,0],\"axis_maximum\":[256,266,%d,0]},"
        "\"print_stats\":{\"state\":\"%s\",\"machine_status\":%d},"
        "\"motion_report\":{\"live_velocity\":%d}}}}",axes,pos,min,max,state,status,speed);
    reply=body;
}
static int build(const char *action){
    queries=0;
    script[0]=reason[0]=0;
    return control_build_manual_script(action,&m,readback,script,sizeof(script),reason,sizeof(reason));
}
int main(void){
    setup(100,"xyz","standby",1,0,"[20,10,100,0]",-2,256);
    const char *moves[]={"move:Z:30","move:Z:-30","move:Z:50","move:Z:-50"};
    for(int i=0;i<4;i++){
        char expected[256];
        snprintf(expected,sizeof(expected),"SAVE_GCODE_STATE NAME=CC2_CONTROL_MOVE\nG91\nG0 Z%s.000 F600\nRESTORE_GCODE_STATE NAME=CC2_CONTROL_MOVE\nM400",moves[i]+7);
        CHECK(build(moves[i]) && queries==1 && !strcmp(script,expected));
        CHECK(!control_build_script(moves[i],&m,script,sizeof(script),reason,sizeof(reason)));
    }
    CHECK(build("move:Z:10") && !queries && strstr(script,"G0 Z10.000 F600\n") && !strstr(script,"M400"));
    CHECK(build("move:Z:-0.1") && !queries);
    CHECK(build("move:X:50") && !queries && strstr(script,"F6000"));
    CHECK(build("move:Y:-30") && !queries);
    const char *bad[]={"move:Z:50.001","move:Z:-51","move:Z:11","move:Z:30junk","move:Z:-50:2","move:Z:nan","move:Z:inf"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++)CHECK(!build(bad[i]) && !queries);
    m.z=NAN; CHECK(!build(moves[0]) && !queries);
    m.z=100;
    strcpy(m.homed_axes,"xy"); CHECK(!build(moves[0]) && !queries);
    strcpy(m.homed_axes,"xyz");
    m.motion_position_at[2]-=60; CHECK(!build(moves[0]) && !queries);
    m.motion_position_at[2]=time(NULL);
    m.motion_snapshot_at-=60; CHECK(!build(moves[0]) && !queries);
    m.motion_snapshot_at=time(NULL);
    m.machine_status=2; CHECK(!build(moves[0]) && !queries);
    m.machine_status=1; m.native_job_active=1; CHECK(!build(moves[0]) && !queries);
    m.native_job_active=0; m.registered=0; CHECK(!build(moves[0]) && !queries);
    m.registered=1; m.stop_report.status=CC2_STATUS_STOPPING; CHECK(!build(moves[0]) && !queries);
    setup(206,"z","complete",1,0,"[5,5,206]",0,256);
    CHECK(build(moves[2])); m.z=206.001; CHECK(!build(moves[2]) && !queries);
    setup(30,"xyz","standby",1,0,"[5,5,30]",-2,256);
    CHECK(build(moves[1])); m.z=29.99; CHECK(!build(moves[1]) && !queries);
    setup(200,"xyz","standby",1,0,"[5,5,200]",0,249);
    CHECK(!build(moves[2]) && queries==1);
    setup(50,"xyz","standby",1,0,"[5,5,50]",1,256); CHECK(!build(moves[3]));
    setup(200,"xyz","standby",1,0,"[5,5,207]",-2,256); CHECK(!build(moves[2]));
    setup(100,"xy","standby",1,0,"[0,0,100]",0,256); CHECK(!build(moves[2]));
    setup(100,"xyz","paused",1,0,"[0,0,100]",0,256); CHECK(!build(moves[2]));
    setup(100,"xyz","printing",1,0,"[0,0,100]",0,256); CHECK(!build(moves[2]));
    setup(100,"xyz","standby",2,0,"[0,0,100]",0,256); CHECK(!build(moves[2]));
    setup(100,"xyz","standby",1,2,"[0,0,100]",0,256); CHECK(!build(moves[2]));
    setup(100,"xyz","standby",1,0,"[0,0,null]",0,256); CHECK(!build(moves[2]));
    setup(100,"xyz","standby",1,0,"[0,0]",0,256); CHECK(!build(moves[2]));
    reply=NULL; CHECK(!build(moves[2]));
    reply="{\"result\":{\"status\":{}}}"; CHECK(!build(moves[2]));
    reply="{\"error\":{}}"; CHECK(!build(moves[2]));
    return 0;
}
'''

if __name__ == '__main__':
    root = Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory() as work:
        unit, exe = Path(work)/'manual.c', Path(work)/'manual'
        unit.write_text(HARNESS, encoding='ascii')
        subprocess.run(['cc', '-std=gnu11', '-O2', '-I',root/'src', '-I',root/'third-party/yyjson', unit,
                        root/'src/control.c', root/'third-party/yyjson/yyjson.c', '-lm', '-o',exe],check=True)
        subprocess.run([exe],check=True)
    print('PASS manual Z steps and travel checks')
