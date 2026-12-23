/* Synthetic messages only. The descriptor is a sentinel for freshness, never used for I/O. */
#include "../src/uds.h"
#include <string.h>
#define CHECK(x) do { if(!(x)) return __LINE__; } while(0)
#define MSG(raw) CHECK(uds_message(&c,raw,sizeof(raw)-1))
#define CHANGE(t,ps) MSG("{\"method\":\"cc2_status\",\"params\":{\"eventtime\":" #t ",\"status\":{\"print_stats\":{" ps "}}}}")
#define VALUE(n) CHECK(uds_job_progress(&c,"part.gcode",42)==(n))
static uds_client c;
int main(void){
    uds_init(&c); c.fd=123;
    MSG("{\"id\":11,\"result\":{\"eventtime\":1,\"status\":{\"print_stats\":{\"state\":\"printing\",\"filename\":\"local/part.gcode\",\"print_progress\":60,\"info\":{\"current_layer\":158}},\"virtual_sdcard\":{\"progress\":0.518}}}}");
    VALUE(60);
    double v;
    CHECK(uds_value(&c,U_PROGRESS,&v)&&v==0.518);
    CHECK(uds_value(&c,U_LAYER,&v)&&v==158);
    CHECK(uds_job_progress(&c,"other.gcode",42)==42);
    CHANGE(2,"\"state\":\"paused\"");VALUE(60);
    CHANGE(3,"\"state\":\"printing\",\"info\":{\"current_layer\":159}");VALUE(60);
    CHANGE(4,"\"print_progress\":0");VALUE(51);
    CHANGE(5,"\"print_progress\":1");VALUE(1);
    CHANGE(6,"\"print_progress\":101");VALUE(51);
    CHANGE(7,"\"print_progress\":73");VALUE(73);
    CHANGE(8,"\"print_progress\":-1");VALUE(51);
    CHANGE(9,"\"print_progress\":73");VALUE(73);
    CHANGE(10,"\"print_progress\":null");VALUE(51);
    CHANGE(11,"\"print_progress\":73");VALUE(73);
    CHANGE(12,"\"print_progress\":0.6");VALUE(51);
    CHANGE(13,"\"print_progress\":100");VALUE(100);
    CHECK(!strcmp(uds_print_state(&c),"printing"));
    CHANGE(14,"\"state\":\"complete\"");VALUE(51);
    CHANGE(15,"\"state\":\"printing\"");VALUE(42);
    CHANGE(16,"\"print_progress\":37");VALUE(37);
    CHANGE(17,"\"filename\":\"next.gcode\"");VALUE(42);
    CHECK(uds_job_progress(&c,"next.gcode",11)==11);
    CHANGE(18,"\"print_progress\":28");
    CHECK(uds_job_progress(&c,"next.gcode",11)==28);
    c.last_rx.tv_sec-=7;
    CHECK(uds_job_progress(&c,"next.gcode",11)==11);
    return 0;
}
