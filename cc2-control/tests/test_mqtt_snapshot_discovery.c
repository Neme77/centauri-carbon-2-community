#define _GNU_SOURCE
/* Reuse the previously qualified socket-level discovery regression oracle. */
#define main snapshot_discovery_fixture_main
#include "mqtt_snapshot_discovery_fixture.h"
#undef main

static void cc2_idle_snapshot(void){
    /* Telemetry fields from a stock Community 4.4.4 reply. */
    static const char reply[] =
        "{\"id\":1002,\"method\":1002,\"result\":{\"error_code\":0,"
        "\"machine_status\":{\"status\":1,\"sub_status\":0},"
        "\"print_status\":{\"state\":\"\",\"enable\":false},"
        "\"extruder\":{\"temperature\":34,\"target\":0,\"filament_detected\":1},"
        "\"gcode_move\":{\"x\":52.5,\"y\":264,\"z\":80.036}}}";
    reset();registered();tick(15);
    assert(wire_snapshot==1&&!mqtt_motion_fresh(&c));
    incoming("elegoo/TEST/another-client/api_response",reply);
    assert(!c.snapshot_len&&!mqtt_motion_fresh(&c));
    incoming("elegoo/TEST/test-client/api_response",reply);
    assert(c.snapshot_len&&mqtt_motion_fresh(&c));
    assert(c.machine_status==1&&c.filament_detected==1&&c.have_extruder_target&&c.have_position);
    tick(16);
    assert(!mqtt_motion_fresh(&c));

    incoming("elegoo/TEST/api_status",
             "{\"method\":6000,\"machine_status\":{\"status\":2},\"print_status\":{\"state\":\"printing\"}}");
    incoming("elegoo/TEST/test-client/api_response",reply);
    assert(mqtt_motion_fresh(&c)&&mqtt_job_state_active(&c,clock_now));
    assert(!strcmp(c.print_state,"printing"));

    reset();registered();tick(15);
    incoming("elegoo/TEST/test-client/api_response",
             "{\"id\":1002,\"method\":1002,\"result\":{\"machine_status\":{\"status\":2},"
             "\"print_status\":{\"state\":\"\"}}}");
    assert(!c.snapshot_len&&!mqtt_motion_fresh(&c));
}
int main(void){
    cc2_idle_snapshot();
    char *args[]={"snapshot-discovery","fixed",NULL};
    return snapshot_discovery_fixture_main(2,args);
}
