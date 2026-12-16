#include "../src/uds.h"
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
static void message(uds_client *c,const char *s){assert(uds_message(c,s,strlen(s)));}
static void stop_frame_eof(void){
 uds_client c;uds_init(&c);
 mqtt_client view={.machine_status=1};
 int pair[2];assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));c.fd=pair[0];
 assert(!fcntl(c.fd,F_SETFL,O_NONBLOCK));
 const char *frame="{\"id\":11,\"result\":{\"eventtime\":1,\"status\":{\"print_stats\":{\"state\":\"cancelled\",\"machine_sub_status\":2503}}}}\003";
 assert(write(pair[1],frame,strlen(frame))==(ssize_t)strlen(frame));
 close(pair[1]);
 uds_process(&c);
 assert(c.messages==1&&c.fd==-1&&!strcmp(c.last_disconnect,"peer_closed"));
 uds_motion_light(&c,&view);
 assert(mqtt_effective_status(&view)==2503);
}
static void mqtt_report(mqtt_client *view,int peer,const char *json){
 const char topic[]="elegoo/test/api_status";
 const size_t size=2+sizeof(topic)-1+strlen(json);
 assert(size<128);
 unsigned char header[]={0x30,(unsigned char)size,0,sizeof(topic)-1};
 assert(write(peer,header,sizeof(header))==(ssize_t)sizeof(header));
 assert(write(peer,topic,sizeof(topic)-1)==(ssize_t)sizeof(topic)-1);
 assert(write(peer,json,strlen(json))==(ssize_t)strlen(json));
 assert(!mqtt_process(view));
}

static void stop_report_order(void){
 uds_client c;uds_init(&c);
 mqtt_client view; mqtt_init(&view);
 int native[2], mqtt[2];
 assert(!socketpair(AF_UNIX,SOCK_STREAM,0,native));
 assert(!socketpair(AF_UNIX,SOCK_STREAM,0,mqtt));
 c.fd=native[0];view.fd=mqtt[0];
 strcpy(view.serial,"test");
 assert(!fcntl(c.fd,F_SETFL,O_NONBLOCK));
 assert(!fcntl(view.fd,F_SETFL,O_NONBLOCK));
 const char *idle="{\"id\":11,\"result\":{\"eventtime\":1,\"status\":{\"print_stats\":{\"state\":\"standby\",\"machine_sub_status\":0}}}}\003";
 const char *complete="{\"method\":\"cc2_status\",\"params\":{\"eventtime\":2,\"status\":{\"print_stats\":{\"state\":\"cancelled\",\"machine_sub_status\":2504}}}}\003";
 assert(write(native[1],idle,strlen(idle))==(ssize_t)strlen(idle));uds_process(&c);
 mqtt_report(&view,mqtt[1],"{\"machine_status\":{\"status\":1,\"sub_status\":2503}}");
 uds_motion_light(&c,&view);
 assert(mqtt_effective_status(&view)==2503);
 mqtt_report(&view,mqtt[1],"{\"machine_status\":{\"status\":1}}");
 uds_motion_light(&c,&view);
 assert(mqtt_effective_status(&view)==2503);
 assert(write(native[1],complete,strlen(complete))==(ssize_t)strlen(complete));uds_process(&c);
 uds_motion_light(&c,&view);
 assert(mqtt_effective_status(&view)==1);
 mqtt_report(&view,mqtt[1],"{\"machine_status\":{\"status\":1,\"sub_status\":2503}}");
 uds_motion_light(&c,&view);
 assert(mqtt_effective_status(&view)==2503);
 close(native[1]);uds_process(&c);close(mqtt[1]);mqtt_close(&view);
}


static void native_report(uds_client *native,int peer,const char *frame){
 assert(write(peer,frame,strlen(frame))==(ssize_t)strlen(frame));
 uds_process(native);
}

static void initial_stop_snapshot(void){
 const char *temperature="{\"method\":\"cc2_status\",\"params\":{\"eventtime\":2,\"status\":{\"extruder\":{\"temperature\":190}}}}\003";
 const char *initial="{\"id\":11,\"result\":{\"eventtime\":1,\"status\":{\"print_stats\":{\"state\":\"cancelled\",\"machine_sub_status\":2503},\"toolhead\":{\"homed_axes\":\"xyz\"}}}}\003";
 const char *new_stop="{\"method\":\"cc2_status\",\"params\":{\"eventtime\":2,\"status\":{\"print_stats\":{\"machine_sub_status\":2503}}}}\003";
 const char *old_idle="{\"id\":11,\"result\":{\"eventtime\":1,\"status\":{\"print_stats\":{\"machine_sub_status\":0}}}}\003";
 for(int order=0;order<4;order++){
  uds_client c;uds_init(&c);
  mqtt_client view={.machine_status=1};
  int pair[2];assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));c.fd=pair[0];
  if(order==0){
   native_report(&c,pair[1],temperature);
   native_report(&c,pair[1],initial);
  }else if(order==1){
   native_report(&c,pair[1],initial);
   native_report(&c,pair[1],temperature);
  }else if(order==2){
   native_report(&c,pair[1],new_stop);
   native_report(&c,pair[1],old_idle);
  }else{
   native_report(&c,pair[1],temperature);
   view.stop_report.status=2503;
   clock_gettime(CLOCK_MONOTONIC,&view.stop_report.received);
   native_report(&c,pair[1],old_idle);
  }
  double sub_status;
  assert(uds_value(&c,U_MACHINE_SUB_STATUS,&sub_status)&&sub_status==(order==3?0:2503));
  uds_motion_light(&c,&view);
  assert(mqtt_effective_status(&view)==2503);
  close(pair[1]);uds_close(&c);
 }
}

static void strict_mqtt_stop_report(void){
 uds_client c;uds_init(&c);
 mqtt_client view;mqtt_init(&view);
 int pair[2],mqtt[2];
 assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));c.fd=pair[0];
 assert(!socketpair(AF_UNIX,SOCK_STREAM|SOCK_NONBLOCK,0,mqtt));view.fd=mqtt[0];
 strcpy(view.serial,"test");
 native_report(&c,pair[1],"{\"id\":11,\"result\":{\"eventtime\":1,\"status\":{\"print_stats\":{\"machine_sub_status\":2503}}}}\003");
 uds_motion_light(&c,&view);
 const char *bad[]={
  "{\"machine_status\":{\"status\":1,\"extra\":{\"sub_status\":%s}}}",
  "{\"extra\":{\"machine_status\":{\"status\":1,\"sub_status\":%s}}}",
  "{\"machine_status\":{\"status\":1,\"sub_status\":%soops}}",
  "{\"machine_status\":{\"status\":1,\"sub_status\":%s.5}}",
  "{\"machine_status\":{\"status\":1,\"sub_status\":\"%s\"}}",
  "{\"machine_status\":{\"status\":1,\"sub_status\":%s}}junk",
 };
 for(int stopping=1;stopping>=0;stopping--){
  for(size_t i=0;i<sizeof(bad)/sizeof(bad[0]);i++){
   char json[100];snprintf(json,sizeof(json),bad[i],stopping?"0":"2503");
   mqtt_report(&view,mqtt[1],json);
   assert(mqtt_effective_status(&view)==(stopping?2503:1));
  }
  mqtt_report(&view,mqtt[1],stopping?"{\"machine_status\":{\"status\":1,\"sub_status\":0}}":
                                    "{\"machine_status\":{\"status\":1,\"sub_status\":2503}}");
  assert(mqtt_effective_status(&view)==(stopping?1:2503));
 }
 close(pair[1]);uds_close(&c);close(mqtt[1]);mqtt_close(&view);
}

static void reconnect_terminal_snapshot(void) {
 const char *stop="{\"id\":11,\"result\":{\"eventtime\":1,\"status\":{\"print_stats\":{\"state\":\"cancelled\",\"machine_sub_status\":2503}}}}\003";
 const char *temperature="{\"method\":\"cc2_status\",\"params\":{\"eventtime\":2,\"status\":{\"extruder\":{\"temperature\":190}}}}\003";
 const char *idle="{\"id\":11,\"result\":{\"eventtime\":1,\"status\":{\"print_stats\":{\"state\":\"standby\",\"machine_sub_status\":0}}}}\003";
 for(int competing=0;competing<2;competing++){
  uds_client c;uds_init(&c);
  mqtt_client view;mqtt_init(&view);view.machine_status=1;
  strcpy(view.serial,"test");
  int native[2],mqtt[2];
  assert(!socketpair(AF_UNIX,SOCK_STREAM,0,native));c.fd=native[0];c.connections++;
  assert(write(native[1],stop,strlen(stop))==(ssize_t)strlen(stop));close(native[1]);
  uds_process(&c);assert(c.fd==-1);
  uds_motion_light(&c,&view);assert(mqtt_stopping(&view));

  assert(!socketpair(AF_UNIX,SOCK_STREAM,0,native));c.fd=native[0];
  c.connections++;c.messages=0;c.eventtime=0; /* Same connection counters as uds_tick. */
  native_report(&c,native[1],temperature);
  if(competing){
   assert(!socketpair(AF_UNIX,SOCK_STREAM|SOCK_NONBLOCK,0,mqtt));view.fd=mqtt[0];
   mqtt_report(&view,mqtt[1],"{\"machine_status\":{\"status\":1,\"sub_status\":2503}}");
  }
  native_report(&c,native[1],idle);
  double sub_status;
  assert(uds_value(&c,U_MACHINE_SUB_STATUS,&sub_status)&&sub_status==0);
  uds_motion_light(&c,&view);
  assert(mqtt_effective_status(&view)==(competing?2503:1));
  native_report(&c,native[1],temperature);
  uds_motion_light(&c,&view);
  assert(mqtt_effective_status(&view)==(competing?2503:1));
  close(native[1]);uds_close(&c);
  if(competing){close(mqtt[1]);mqtt_close(&view);}
 }
}

int main(int argc,char **argv){
 if(argc>1&&!strcmp(argv[1],"initial-stop-snapshot")){initial_stop_snapshot();return 0;}
 if(argc>1&&!strcmp(argv[1],"strict-mqtt-stop-report")){strict_mqtt_stop_report();return 0;}
 if(argc>1&&!strcmp(argv[1],"reconnect-terminal-snapshot")){reconnect_terminal_snapshot();return 0;}
 reconnect_terminal_snapshot();
 initial_stop_snapshot();
 strict_mqtt_stop_report();
 if(argc>1&&!strcmp(argv[1],"stop-report-order")){stop_report_order();return 0;}
 if(argc>1&&!strcmp(argv[1],"stop-frame-eof")){stop_frame_eof();return 0;}
 stop_frame_eof();
 stop_report_order();
 uds_client c;uds_init(&c);int pair[2];assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));c.fd=pair[0];
 message(&c,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":2,\"status\":{\"gcode_move\":{\"speed_factor\":0.5}}}}");
 assert(!uds_fresh(&c));
 /* An earlier initial snapshot must not overwrite the preceding notification. */
 message(&c,"{\"id\":11,\"result\":{\"eventtime\":1,\"status\":{\"extruder\":{\"temperature\":210,\"target\":210},\"gcode_move\":{\"speed_factor\":1,\"extrude_factor\":1},\"fan\":{\"speed\":0.6,\"rpm\":8700},\"print_stats\":{\"filename\":\"local/cube.gcode\",\"info\":{\"current_layer\":4,\"total_layer\":null},\"print_duration\":60},\"virtual_sdcard\":{\"progress\":0.25}}}}");
 double v;assert(uds_value(&c,U_SPEED_FACTOR,&v)&&v==0.5);
 assert(uds_value(&c,U_FLOW_FACTOR,&v)&&v==1);
 mqtt_client view;memset(&view,0,sizeof(view));strcpy(view.filename,"cube.gcode");view.machine_status=2;view.chamber_temp=26;view.box_fan=25.5;
 uds_overlay(&c,&view);assert(view.extruder_temp==210&&view.part_fan==153);
 assert(view.current_layer==4&&view.progress==25&&view.print_duration==60);
 assert(view.machine_status==2&&view.chamber_temp==26&&view.box_fan==25.5);
 message(&c,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":3,\"status\":{\"extruder\":{\"temperature\":211},\"gcode_move\":{\"extrude_factor\":0.95},\"print_stats\":{\"info\":{\"total_layer\":null}}}}}");
 assert(uds_value(&c,U_ET,&v)&&v==211);assert(uds_value(&c,U_EG,&v)&&v==210);
 assert(uds_value(&c,U_LAYER,&v)&&v==4);assert(uds_value(&c,U_FLOW_FACTOR,&v)&&v==0.95);
 message(&c,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":4,\"status\":{\"fan\":{\"speed\":9},\"virtual_sdcard\":{\"progress\":null}}}}");
 assert(uds_value(&c,U_PF,&v)&&v==0.6);assert(uds_value(&c,U_PROGRESS,&v)&&v==0.25);
 strcpy(view.filename,"different.gcode");view.current_layer=90;uds_overlay(&c,&view);assert(view.current_layer==90);
 { uds_client h;uds_init(&h);h.fd=c.fd;h.ready=1;
 /* Direct readback wins over a stale MQTT snapshot, including empty axes. */
 message(&h,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":5,\"status\":{\"toolhead\":{\"homed_axes\":\"xyz\"},\"output_pin led_pin\":{\"value\":0}}}}");
 strcpy(view.homed_axes,"x");view.led_status=1;uds_motion_light(&h,&view);
 assert(!strcmp(view.homed_axes,"xyz")&&view.led_status==0);
 message(&h,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":6,\"status\":{\"toolhead\":{\"homed_axes\":\"\"},\"output_pin led_pin\":{\"value\":1}}}}");
 uds_motion_light(&h,&view);assert(!view.homed_axes[0]&&view.led_status==1);
 message(&h,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":7,\"status\":{\"toolhead\":{\"homed_axes\":\"xx\"}}}}");
 strcpy(view.homed_axes,"xyz");uds_motion_light(&h,&view);assert(!view.homed_axes[0]);
 h.last_rx.tv_sec-=10;strcpy(view.homed_axes,"xyz");uds_motion_light(&h,&view);assert(!view.homed_axes[0]);
 }
 c.last_rx.tv_sec-=10;strcpy(view.homed_axes,"xyz");uds_motion_light(&c,&view);assert(!view.homed_axes[0]);assert(!uds_value(&c,U_ET,&v));view.extruder_temp=200;uds_overlay(&c,&view);assert(view.extruder_temp==200);
 message(&c,"{\"id\":12,\"result\":{\"state\":\"ready\"}}");assert(uds_fresh(&c));
 assert(!uds_message(&c,"{broken",7));
 struct timespec saved_rx=c.last_rx;unsigned long saved_messages=c.messages;
 message(&c,"{\"id\":0,\"report\":{\"message\":\"vendor report\"}}");
 message(&c,"{\"method\":\"other_notification\",\"params\":{}}");
 assert(c.ignored_messages==2&&c.messages==saved_messages&&c.fd>=0);
 assert(c.last_rx.tv_sec==saved_rx.tv_sec&&c.last_rx.tv_nsec==saved_rx.tv_nsec);
 assert(uds_value(&c,U_SPEED_FACTOR,&v)&&v==0.5);
 /* Native reports must neither refresh sensors nor claim a current fault. */
 message(&c,"{\"id\":0,\"report\":{\"error_code\":1264,\"error_level\":2,\"message\":\"Clog\\n\\u00e8 <script>\"}}");
 assert(c.report_sequence==1&&c.report_code==1264&&c.report_level==2);
 message(&c,"{\"report\":{\"error_code\":1264,\"error_level\":2,\"message\":\"Clog\\n\\u00e8 <script>\"}}");
 assert(c.report_sequence==1);
 assert(!strcmp(c.report_message,"\"Clog\\n\\u00e8 <script>\""));
 assert(c.messages==saved_messages&&c.last_rx.tv_sec==saved_rx.tv_sec&&c.last_rx.tv_nsec==saved_rx.tv_nsec);
 message(&c,"{\"report\":{\"error_code\":0,\"error_level\":0,\"message\":\"ok\"}}");
 assert(c.report_sequence==1&&c.report_code==1264);
 message(&c,"{\"report\":{\"error_code\":1.5,\"error_level\":2}}");
 message(&c,"{\"report\":{\"error_code\":803,\"error_level\":9}}");
 assert(c.report_sequence==1);
 message(&c,"{\"report\":{\"error_code\":9999,\"error_level\":1,\"message\":\"bad\\q\"}}");
 assert(c.report_sequence==2&&c.report_code==9999&&!strcmp(c.report_message,"null"));
 char huge_report[1300];memset(huge_report,'x',sizeof(huge_report));
 const char *prefix="{\"report\":{\"error_code\":803,\"error_level\":2,\"message\":\"";
 memcpy(huge_report,prefix,strlen(prefix));strcpy(huge_report+1200,"\"}}");message(&c,huge_report);
 assert(c.report_sequence==3&&!strcmp(c.report_message,"null"));
 message(&c,"{\"report\":{\"error_code\":0,\"error_level\":3,\"message\":\"Resume\"}}");
 assert(c.report_sequence==4&&c.report_level==3);
 message(&c,"{\"id\":13,\"error\":{\"message\":\"unsupported endpoint\"}}");
 assert(c.fd>=0&&c.report_sequence==4);
 assert(!uds_message(&c,"{\"id\":11,\"error\":{}}",strlen("{\"id\":11,\"error\":{}}")));
 assert(!strcmp(c.parse_error,"subscription_error"));
 assert(!uds_message(&c,"{\"id\":12,\"error\":{}}",strlen("{\"id\":12,\"error\":{}}")));
 assert(!strcmp(c.parse_error,"heartbeat_error"));
 assert(!fcntl(c.fd,F_SETFL,O_NONBLOCK));
 const char *frame="{\"method\":\"cc2_status\",\"params\":{\"eventtime\":5,\"status\":{\"gcode_move\":{\"speed_factor\":1.3}}}}\003";
 assert(write(pair[1],frame,10)==10);uds_process(&c);assert(c.used==10);
 assert(write(pair[1],frame+10,strlen(frame)-10)==(ssize_t)strlen(frame)-10);uds_process(&c);
 assert(uds_value(&c,U_SPEED_FACTOR,&v)&&v==1.3&&c.used==0);
 message(&c,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":6,\"status\":{\"print_stats\":{\"filename\":\"local/next.gcode\"}}}}");
 assert(!uds_value(&c,U_LAYER,&v)&&!uds_value(&c,U_PROGRESS,&v));
 /* The Canvas channel and how the print stands arrive in the same stream as filament_used. */
 message(&c,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":7,\"status\":{\"canvas_dev\":{\"active_cid\":2},\"print_stats\":{\"state\":\"printing\"}}}}");
 assert(uds_value(&c,U_CANVAS_CHANNEL,&v)&&v==2&&!strcmp(uds_print_state(&c),"printing"));
 message(&c,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":8,\"status\":{\"canvas_dev\":{\"active_cid\":-1},\"print_stats\":{\"state\":\"complete\"}}}}");
 assert(uds_value(&c,U_CANVAS_CHANNEL,&v)&&v==-1&&!strcmp(uds_print_state(&c),"complete"));
 message(&c,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":9,\"status\":{\"canvas_dev\":{\"active_cid\":99},\"print_stats\":{\"state\":\"Bad <b>\"}}}}");
 assert(uds_value(&c,U_CANVAS_CHANNEL,&v)&&v==-1&&!strcmp(uds_print_state(&c),"complete"));
 /* The mesh the printer applies: a profile name, empty once cleared; other text is ignored. */
 message(&c,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":10,\"status\":{\"bed_mesh\":{\"profile_name\":\"cc2_0123456789abcdef\"}}}}");
 assert(!strcmp(uds_mesh_profile(&c),"cc2_0123456789abcdef"));
 message(&c,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":11,\"status\":{\"bed_mesh\":{\"profile_name\":\"a b\"}}}}");
 assert(!strcmp(uds_mesh_profile(&c),"cc2_0123456789abcdef"));
 message(&c,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":12,\"status\":{\"bed_mesh\":{\"profile_name\":\"\"}}}}");
 assert(!strcmp(uds_mesh_profile(&c),""));
 /* Cancelled print state arrives before the stop macros finish. */
 view.machine_status=1;
 message(&c,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":13,\"status\":{\"print_stats\":{\"state\":\"cancelled\",\"machine_sub_status\":2503}}}}");
 uds_motion_light(&c,&view);
 assert(mqtt_effective_status(&view)==CC2_STATUS_STOPPING&&view.machine_status==1);
 c.last_rx.tv_sec-=10;uds_motion_light(&c,&view);
 assert(mqtt_effective_status(&view)==CC2_STATUS_STOPPING);
 message(&c,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":14,\"status\":{\"print_stats\":{\"state\":\"cancelled\",\"machine_sub_status\":2504}}}}");
 uds_motion_light(&c,&view);
 assert(mqtt_effective_status(&view)==1);
 close(pair[1]);uds_process(&c);assert(c.fd==-1&&!c.ready&&!c.present&&!uds_print_state(&c)&&!uds_mesh_profile(&c));
 assert(c.disconnects==1&&!strcmp(c.last_disconnect,"peer_closed"));
 assert(c.report_sequence==4&&!strcmp(c.report_message,"\"Resume\""));
 message(&c,"{\"report\":{\"error_code\":1263,\"error_level\":1}}");
 message(&c,"{\"report\":{\"error_code\":2002,\"error_level\":3,\"message\":\"connect mqtt success\"}}");
 assert(c.report_code==2002&&c.alert.code==1263&&c.alert.level==1&&c.alert.sequence+1==c.report_sequence);
 uds_init(&c);assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));c.fd=pair[0];
 assert(!fcntl(c.fd,F_SETFL,O_NONBLOCK));
 const char *bad="{broken\003";
 assert(write(pair[1],bad,strlen(bad))==(ssize_t)strlen(bad));uds_process(&c);
 assert(c.fd==-1&&c.disconnects==1&&!strcmp(c.last_disconnect,"invalid_json"));close(pair[1]);
 uds_init(&c);uds_tick(&c,"/nonexistent/cc2-test-socket");assert(c.fd==-1);
 /* elegoo_printer keeps every request in memory: only a silent stream is probed. */
 uds_init(&c);assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));c.fd=pair[0];
 assert(!fcntl(c.fd,F_SETFL,O_NONBLOCK)&&!fcntl(pair[1],F_SETFL,O_NONBLOCK));
 clock_gettime(CLOCK_MONOTONIC,&c.last_rx);c.last_ping=c.last_rx;
 char out[4096];ssize_t got;
 uds_tick(&c,"/unused");got=read(pair[1],out,sizeof(out)-1);assert(got>0);out[got]=0;
 assert(strstr(out,"objects/subscribe")&&strstr(out,"gcode/subscribe_report")&&!strstr(out,"\"method\":\"info\""));
 c.last_ping.tv_sec-=10;uds_tick(&c,"/unused");assert(read(pair[1],out,sizeof(out)-1)<0);
 c.last_rx.tv_sec-=3;uds_tick(&c,"/unused");got=read(pair[1],out,sizeof(out)-1);assert(got>0);out[got]=0;
 assert(strstr(out,"\"method\":\"info\""));
 uds_tick(&c,"/unused");assert(read(pair[1],out,sizeof(out)-1)<0);
 message(&c,"{\"id\":12,\"result\":{\"state\":\"ready\"}}");c.last_ping.tv_sec-=10;
 uds_tick(&c,"/unused");assert(read(pair[1],out,sizeof(out)-1)<0);
 c.last_rx.tv_sec-=6;uds_tick(&c,"/unused");
 assert(c.fd==-1&&!strcmp(c.last_disconnect,"receive_timeout"));close(pair[1]);
 /* exclude_object values are kept as raw JSON, so /api/exclude-objects needs no query. */
 uds_init(&c);assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));c.fd=pair[0];
 char live[1024];assert(uds_exclude_status(&c,live,sizeof(live))<0);
 message(&c,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":5,\"status\":{\"exclude_object\":{\"current_object\":\"B\"}}}}");
 message(&c,"{\"id\":11,\"result\":{\"eventtime\":4,\"status\":{\"exclude_object\":{\"excluded_objects\":[\"A \\\"x\\\"\"],\"current_object\":\"A\"}}}}");
 assert(!strcmp(c.current_object,"\"B\"")&&!strcmp(c.excluded_objects,"[\"A \\\"x\\\"\"]"));
 assert(uds_exclude_status(&c,live,sizeof(live))>0);
 assert(!strcmp(live,"{\"result\":{\"status\":{\"exclude_object\":{\"excluded_objects\":[\"A \\\"x\\\"\"],\"current_object\":\"B\"}}}}"));
 message(&c,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":6,\"status\":{\"exclude_object\":{\"current_object\":null}}}}");
 assert(!strcmp(c.current_object,"null")&&uds_exclude_status(&c,live,10)<0);
 char big[9100];int length=snprintf(big,sizeof(big),"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":7,\"status\":{\"exclude_object\":{\"excluded_objects\":[\"");
 memset(big+length,'a',8300);length+=8300;
 length+=snprintf(big+length,sizeof(big)-(size_t)length,"\"]}}}}");
 assert(uds_message(&c,big,(size_t)length)&&!c.have_excluded_objects&&uds_exclude_status(&c,live,sizeof(live))<0);
 uds_close(&c);assert(!c.have_current_object);close(pair[1]);
 /* Head state is independent of slot presence; stale/malformed values cannot authorize Canvas. */
 assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));uds_init(&c);c.fd=pair[0];
 message(&c,"{\"id\":11,\"result\":{\"eventtime\":1,\"status\":{\"filament_switch_sensor filament_sensor\":{\"filament_detected\":false},\"canvas_dev\":{\"active_cid\":-1},\"print_stats\":{\"state\":\"standby\"}}}}");
 uds_motion_light(&c,&view);assert(view.canvas_direct_known&&!view.canvas_head_loaded&&view.canvas_direct_active==-1&&view.canvas_direct_idle);
 message(&c,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":2,\"status\":{\"filament_switch_sensor filament_sensor\":{\"filament_detected\":true},\"canvas_dev\":{\"active_cid\":1}}}}");
 uds_motion_light(&c,&view);assert(view.canvas_direct_known&&view.canvas_head_loaded&&view.canvas_direct_active==1);
 message(&c,"{\"method\":\"cc2_status\",\"params\":{\"eventtime\":3,\"status\":{\"filament_switch_sensor filament_sensor\":{\"filament_detected\":null}}}}");
 uds_motion_light(&c,&view);assert(!view.canvas_direct_known);
 uds_close(&c);uds_motion_light(&c,&view);assert(!view.canvas_direct_known);close(pair[1]);
 /* A passive report never grants telemetry freshness or changes command state. */
 uds_init(&c);
 const char *report="{\"method\":\"cc2_report\",\"params\":{\"response\":\"probe: 1.234\"}}";
 message(&c,report);assert(c.console.count==0);
 uds_console_lease(&c);message(&c,report);
 assert(c.console.count==1&&c.console.sequence==1&&!strcmp(c.console.lines[0],report));
 assert(!uds_fresh(&c)&&c.messages==0);
 for(int i=0;i<100;i++)message(&c,report);
 assert(c.console.count==20&&c.console.dropped==81);
 c.console.rate_start.tv_sec-=2;
 for(int i=0;i<20;i++)message(&c,report);
 assert(c.console.count==32&&c.console.dropped==89);
 c.console.until.tv_sec-=20;message(&c,report);assert(c.console.sequence==40);
 uds_console_lease(&c);c.console.rate_start.tv_sec-=2;
 char large[2048];memset(large,'x',sizeof(large));
 memcpy(large,report,strlen(report)-3);
 /* A valid oversized response is refused without evicting any retained line. */
 snprintf(large,sizeof(large),"{\"method\":\"cc2_report\",\"params\":{\"response\":\"%01500d\"}}",1);
 message(&c,large);assert(c.console.count==32&&c.console.dropped==90);
 puts("PASS UDS initial/delta merge, ordering, scaling, job matching, stale fallback, fragmented frames, silence-only probes and exclude_object state");
 return 0;
}
