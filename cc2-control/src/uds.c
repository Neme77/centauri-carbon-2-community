#include "uds.h"
#include "cc2_json.h"
#include "print_events.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static const char subscription[] = "{\"id\":11,\"method\":\"objects/subscribe\",\"params\":{\"objects\":{\"extruder\":[\"temperature\",\"target\",\"pressure_advance\"],\"heater_bed\":[\"temperature\",\"target\"],\"gcode_move\":[\"speed_factor\",\"extrude_factor\",\"homing_origin\"],\"motion_report\":[\"live_velocity\"],\"toolhead\":[\"homed_axes\"],\"filament_switch_sensor filament_sensor\":[\"filament_detected\"],\"output_pin led_pin\":[\"value\"],\"print_stats\":[\"filename\",\"state\",\"info\",\"print_duration\",\"total_duration\",\"filament_used\",\"cavity_temperature_mode\",\"machine_sub_status\",\"print_progress\"],\"canvas_dev\":[\"active_cid\"],\"bed_mesh\":[\"profile_name\"],\"virtual_sdcard\":[\"progress\"],\"exclude_object\":[\"excluded_objects\",\"current_object\"],\"fan\":[\"speed\",\"rpm\"],\"fan_generic fan1\":[\"speed\",\"rpm\"],\"controller_fan board_cooling_fan\":[\"speed\",\"rpm\"],\"heater_fan heatbreak_cooling_fan\":[\"speed\",\"rpm\"]},\"response_template\":{\"method\":\"cc2_status\"}}}\003"
 "{\"id\":13,\"method\":\"gcode/subscribe_report\",\"params\":{\"response_template\":{\"method\":\"cc2_report\"}}}\003";
static const char canvas_subscription[] = "{\"id\":11,\"method\":\"objects/subscribe\",\"params\":{\"objects\":{\"extruder\":[\"temperature\",\"target\",\"pressure_advance\"],\"heater_bed\":[\"temperature\",\"target\"],\"gcode_move\":[\"speed_factor\",\"extrude_factor\",\"homing_origin\"],\"motion_report\":[\"live_velocity\"],\"toolhead\":[\"homed_axes\"],\"filament_switch_sensor filament_sensor\":[\"filament_detected\"],\"output_pin led_pin\":[\"value\"],\"print_stats\":[\"filename\",\"state\",\"info\",\"print_duration\",\"total_duration\",\"filament_used\",\"cavity_temperature_mode\",\"machine_sub_status\",\"print_progress\"],\"canvas_dev\":[\"type\",\"active_did\",\"active_cid\",\"auto_plug_in_enable\",\"canvas_lite\"],\"bed_mesh\":[\"profile_name\"],\"virtual_sdcard\":[\"progress\"],\"exclude_object\":[\"excluded_objects\",\"current_object\"],\"fan\":[\"speed\",\"rpm\"],\"fan_generic fan1\":[\"speed\",\"rpm\"],\"controller_fan board_cooling_fan\":[\"speed\",\"rpm\"],\"heater_fan heatbreak_cooling_fan\":[\"speed\",\"rpm\"]},\"response_template\":{\"method\":\"cc2_status\"}}}\003"
 "{\"id\":13,\"method\":\"gcode/subscribe_report\",\"params\":{\"response_template\":{\"method\":\"cc2_report\"}}}\003";
static const char heartbeat[]="{\"id\":12,\"method\":\"info\",\"params\":{}}\003";
static double elapsed(struct timespec a,struct timespec b){return (double)(a.tv_sec-b.tv_sec)+(a.tv_nsec-b.tv_nsec)/1e9;}
static struct timespec now_mono(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t;}
/* Canvas has a small typed cache. A malformed/incomplete view falls back to MQTT;
 * a missing member in a delta retains its previous value, including empty slots. */
enum { CS_CID=1,CS_STATUS=2,CS_BRAND=4,CS_CODE=8,CS_NAME=16,CS_TYPE=32,
       CS_COLOR=64,CS_MIN=128,CS_MAX=256,CS_ALL=511 };
enum { CC_TYPE=1,CC_ACTIVE_DID=2,CC_ACTIVE_CID=4,CC_REFILL=8,CC_DID=16,
       CC_CONNECTED=32,CC_ALL=63 };
static int uds_val_json(yyjson_val *v,char *out,size_t cap){
 size_t len=0;
 char *text=yyjson_val_write(v,YYJSON_WRITE_NOFLAG,&len);
 if(!text)return 0;
 int ok=len<cap;
 if(ok){memcpy(out,text,len);out[len]=0;}
 free(text);
 return ok;
}
static int canvas_literal(yyjson_val *o,const char *key,char *out,size_t cap){
 yyjson_val *v=yyjson_obj_get(o,key);
 const char *s=cc2_json_val_str(v);
 if(!s)return 0;
 for(const unsigned char *p=(const unsigned char *)s;*p;p++)if(*p<32)return 0;
 return uds_val_json(v,out,cap);
}
static int canvas_int(yyjson_val *o,const char *key,int low,int high,int *out){
 double v;if(!cc2_json_num(o,key,&v)||v<low||v>high||floor(v)!=v)return 0;
 *out=(int)v;return 1;
}
static int canvas_temp(yyjson_val *o,const char *key,double *out){
 yyjson_val *v=yyjson_obj_get(o,key);if(!v)return 0;
 double value;
 if(yyjson_is_str(v)){
  const char *s=cc2_json_val_str(v);if(!s)return 0;
  for(const unsigned char *p=(const unsigned char *)s;*p;p++)if(*p<32)return 0;
  if(!*s){*out=0;return 1;}
  char *q;errno=0;value=strtod(s,&q);
  if(q==s||errno||!isfinite(value))return 0;
  while(isspace((unsigned char)*q))q++;
  if(*q&&strcmp(q,"\xe2\x84\x83")&&strcmp(q,"C")&&strcmp(q,"\xc2\xb0" "C"))return 0;
 }else if(!cc2_json_val_num(v,&value))return 0;
 if(value<0||value>1000)return 0;
 *out=value;return 1;
}
static int canvas_color(yyjson_val *o,char *out,size_t cap){
 const char *s=cc2_json_str(o,"color");if(!s)return 0;
 if(!*s){snprintf(out,cap,"\"\"");return 1;}
 size_t length=strlen(s);const char *hex=NULL;
 if(length==8&&s[0]=='0'&&(s[1]=='x'||s[1]=='X'))hex=s+2;
 if(length==7&&s[0]=='#')hex=s+1;
 if(!hex)return 0;
 for(int i=0;i<6;i++)if(!isxdigit((unsigned char)hex[i]))return 0;
 if(cap<10)return 0;
 out[0]='"';out[1]='#';for(int i=0;i<6;i++)out[i+2]=(char)toupper((unsigned char)hex[i]);
 out[8]='"';out[9]=0;return 1;
}
static int canvas_slot_merge(uds_canvas_slot *s,yyjson_val *o,int slot,int older){
 int value;
 if((!older||!(s->present&CS_CID))&&yyjson_obj_get(o,"cid")){if(!canvas_int(o,"cid",slot,slot,&value))return 0;s->cid=value;s->present|=CS_CID;}
 if((!older||!(s->present&CS_STATUS))&&yyjson_obj_get(o,"status")){if(!canvas_int(o,"status",0,255,&value))return 0;s->status=value;s->present|=CS_STATUS;}
 yyjson_val *f=cc2_json_obj(o,"filament");
 if(yyjson_obj_get(o,"filament")&&!f)return 0;
 if(!f)return 1;
#define CSTRING(key,member,flag) do {if((!older||!(s->present&flag))&&yyjson_obj_get(f,key)){if(!canvas_literal(f,key,s->member,sizeof(s->member)))return 0;s->present|=flag;}} while(0)
 CSTRING("manufacturer",brand,CS_BRAND);CSTRING("code",code,CS_CODE);
 CSTRING("detailed_type",name,CS_NAME);CSTRING("type",type,CS_TYPE);
#undef CSTRING
 if((!older||!(s->present&CS_COLOR))&&yyjson_obj_get(f,"color")){if(!canvas_color(f,s->color,sizeof(s->color)))return 0;s->present|=CS_COLOR;}
 if((!older||!(s->present&CS_MIN))&&yyjson_obj_get(f,"nozzle_min_temp")){if(!canvas_temp(f,"nozzle_min_temp",&s->min_temp))return 0;s->present|=CS_MIN;}
 if((!older||!(s->present&CS_MAX))&&yyjson_obj_get(f,"nozzle_max_temp")){if(!canvas_temp(f,"nozzle_max_temp",&s->max_temp))return 0;s->present|=CS_MAX;}
 if((s->present&(CS_MIN|CS_MAX))==(CS_MIN|CS_MAX)&&s->min_temp>s->max_temp)return 0;
 return 1;
}
static void canvas_merge(uds_client *c,yyjson_val *status,int older){
 if(!c->canvas_enabled)return;
 if(older&&c->ready)return;
 if(older&&c->canvas.revision&&!c->canvas.valid)return;
 yyjson_val *o=cc2_json_obj(status,"canvas_dev");
 if(!yyjson_obj_get(status,"canvas_dev"))return;
 if(!o){if(!older)memset(&c->canvas,0,sizeof(c->canvas));return;}
 /* Older initial replies fill missing members without replacing newer delta data. */
 uds_canvas *v=&c->canvas;int valid=1,value;
 if((!older||!(v->present&CC_TYPE))&&yyjson_obj_get(o,"type")){
  const char *type=cc2_json_str(o,"type");
  if(!type||strcmp(type,"lite"))valid=0;
  else v->present|=CC_TYPE;
 }
#define CINT(key,member,flag,low,high) do {if((!older||!(v->present&flag))&&yyjson_obj_get(o,key)){if(!canvas_int(o,key,low,high,&value))valid=0;else {v->member=value;v->present|=flag;}}} while(0)
 CINT("active_did",active_did,CC_ACTIVE_DID,-1,31);
 CINT("active_cid",active_cid,CC_ACTIVE_CID,-1,3);
 CINT("auto_plug_in_enable",auto_refill,CC_REFILL,0,1);
#undef CINT
 yyjson_val *lite=cc2_json_obj(o,"canvas_lite");
 if(older&&lite&&(v->present&CC_DID)&&yyjson_obj_get(lite,"did")&&
    (!canvas_int(lite,"did",0,31,&value)||value!=v->did))return;
 if(yyjson_obj_get(o,"canvas_lite")&&!lite)valid=0;
 if(lite){
  if((!older||!(v->present&CC_DID))&&yyjson_obj_get(lite,"did")){if(!canvas_int(lite,"did",0,31,&value))valid=0;else {if((v->present&CC_DID)&&v->did!=value){memset(v->slots,0,sizeof(v->slots));v->present&=~CC_CONNECTED;}v->did=value;v->present|=CC_DID;}}
  if((!older||!(v->present&CC_CONNECTED))&&yyjson_obj_get(lite,"connected")){if(!canvas_int(lite,"connected",0,1,&value))valid=0;else {v->connected=value;v->present|=CC_CONNECTED;}}
  static const char *const channel_keys[]={"channels0","channels1","channels2","channels3"};
  for(int i=0;i<4;i++){
   const char *key=channel_keys[i];yyjson_val *slot=cc2_json_obj(lite,key);
   if(yyjson_obj_get(lite,key)&&(!slot||!canvas_slot_merge(&v->slots[i],slot,i,older)))valid=0;
  }
 }
 if(!valid){v->present=0;for(int i=0;i<4;i++)v->slots[i].present=0;v->valid=0;return;}
 v->valid=1;v->revision++;
}

static int filename_read(yyjson_val *o,char *out,size_t cap){
 const char *s=cc2_json_str(o,"filename");if(!s)return 0;
 size_t n=0;for(;s[n];n++){if((unsigned char)s[n]<32||n+1>=cap)return 0;out[n]=s[n];}
 out[n]=0;return 1;
}
/* bed_mesh.profile_name: empty after BED_MESH_CLEAR, else a profile such as
 * default, ADAPTIVE or cc2_<id>. Other characters or longer names are ignored. */
static int profile_read(yyjson_val *o,char *out,size_t cap){
 const char *s=cc2_json_str(o,"profile_name");if(!s)return 0;
 size_t n=0;
 for(;s[n];n++){if(!(isalnum((unsigned char)s[n])||s[n]=='_'||s[n]=='-')||n+1>=cap)return 0;out[n]=s[n];}
 out[n]=0;return 1;
}
/* A short lowercase word, such as print_stats.state; anything else is ignored. */
static int word_read(yyjson_val *o,const char *key,char *out,size_t cap){
 const char *s=cc2_json_str(o,key);if(!s)return 0;
 size_t n=0;
 for(;s[n];n++){if(!((s[n]>='a'&&s[n]<='z')||s[n]=='_')||n+1>=cap)return 0;out[n]=s[n];}
 out[n]=0;return n>0;
}
/* Keeps one exclude_object value as raw JSON, an array or string (open) or null,
 * so /api/exclude-objects can repeat it without querying the printer. A value
 * that does not fit is forgotten, which sends that route back to its query. */
static void exclude_value(yyjson_val *o,const char *key,char open,char *out,size_t cap,int *have,int older){
 yyjson_val *v=yyjson_obj_get(o,key);
 if(!v||(older&&*have))return;
 int ok=(open=='['?yyjson_is_arr(v):yyjson_is_str(v))||yyjson_is_null(v);
 if(!ok||!uds_val_json(v,out,cap)){*have=0;return;}
 *have=1;
}
static const struct {const char *object,*key;enum uds_field field;double min,max;} fields[]={
 {"extruder","temperature",U_ET,-100,1000},{"extruder","target",U_EG,0,1000},
 {"heater_bed","temperature",U_BT,-100,1000},{"heater_bed","target",U_BG,0,1000},
 {"controller_fan board_cooling_fan","speed",U_CF,0,1},
 {"heater_fan heatbreak_cooling_fan","speed",U_HF,0,1},
 {"fan","speed",U_PF,0,1},{"fan_generic fan1","speed",U_AF,0,1},
 {"controller_fan board_cooling_fan","rpm",U_CRPM,0,100000},
 {"heater_fan heatbreak_cooling_fan","rpm",U_HRPM,0,100000},
 {"fan","rpm",U_PRPM,0,100000},{"fan_generic fan1","rpm",U_ARPM,0,100000},
 {"gcode_move","speed_factor",U_SPEED_FACTOR,0,100},
 {"gcode_move","extrude_factor",U_FLOW_FACTOR,0,100},
 {"motion_report","live_velocity",U_LIVE_SPEED,0,10000},
 {"virtual_sdcard","progress",U_PROGRESS,0,1},
 {"print_stats","print_duration",U_DURATION,0,INT_MAX},
 {"print_stats","total_duration",U_TOTAL_DURATION,0,INT_MAX},
 /* Net extruder travel of the current print in mm; retractions can make it dip. */
 {"print_stats","filament_used",U_FILAMENT_USED,-1e6,1e9},
 /* The Canvas channel that feeds the extruder, -1 for none. It arrives with filament_used,
  * so a colour change is seen when it happens; MQTT canvas_info reports it seconds later. */
 {"canvas_dev","active_cid",U_CANVAS_CHANNEL,-1,31},
 /* Exhaust grille: 0 open, 1 closed (chamber hold); absent without the grille servo. */
 {"print_stats","cavity_temperature_mode",U_CAVITY_MODE,0,1},
 {"print_stats","machine_sub_status",U_MACHINE_SUB_STATUS,0,INT_MAX},
 {"extruder","pressure_advance",U_PRESSURE_ADVANCE,0,100}
};
/* Preserve a bounded JSON string with lowercase \uXXXX escapes.
 * Oversize text becomes null. */
static void report_text(yyjson_val *o,char *out,size_t cap){
 strcpy(out,"null");
 yyjson_val *v=yyjson_obj_get(o,"message");
 if(!cc2_json_val_str(v))return;
 size_t len=0;
 char *text=yyjson_val_write(v,YYJSON_WRITE_ESCAPE_UNICODE,&len);
 if(!text)return;
 if(len<cap){
  for(size_t i=0;i+5<len;i++){
   if(text[i]=='\\'&&text[i+1]=='u'){
    for(size_t j=2;j<6;j++)text[i+j]=(char)tolower((unsigned char)text[i+j]);
    i+=5;
   }
  }
  memcpy(out,text,len);out[len]=0;
 }
 free(text);
}
static int vendor_report(uds_client *c,yyjson_val *root){
 yyjson_val *o=cc2_json_obj(root,"report");
 double code,level;
 if(!o||!cc2_json_num(o,"error_code",&code)||code<0||code>INT_MAX||floor(code)!=code||
    !cc2_json_num(o,"error_level",&level)||level<0||level>3||floor(level)!=level)return 0;
 /* Ordinary successful output must not overwrite the last warning/error.
  * RESUME (3) is a new event, not a guaranteed global fault clearance. */
 if(code==0&&level==0)return 1;
 char text[sizeof(c->report_message)];report_text(o,text,sizeof(text));
 if(c->report_sequence&&c->report_code==(int)code&&c->report_level==(int)level&&
    !strcmp(c->report_message,text))return 1;
 c->report_code=(int)code;c->report_level=(int)level;
 c->report_sequence++;c->report_received=now_mono();
 clock_gettime(CLOCK_REALTIME,&c->report_identity);
 memcpy(c->report_message,text,sizeof(text));
 if(level==1||level==2){
  pe_warning(c->events,c->report_code,c->report_level);
  c->alert.sequence=c->report_sequence;c->alert.code=c->report_code;c->alert.level=c->report_level;
  c->alert.received=c->report_received;c->alert.identity=c->report_identity;
  memcpy(c->alert.message,c->report_message,sizeof(c->alert.message));
 }
 return 1;
}
void uds_console_lease(uds_client *c) {
 c->console.until=now_mono();c->console.until.tv_sec+=12;
}
static void console_report(uds_client *c,const char *json,size_t length) {
 uds_console *log=&c->console;struct timespec now=now_mono();
 if(!log->until.tv_sec||elapsed(now,log->until)>=0)return;
 if(elapsed(now,log->rate_start)>=1){log->rate_start=now;log->rate_count=0;}
 if(length>=UDS_CONSOLE_LINE||log->rate_count++>=20){log->dropped++;return;}
 if(log->count==UDS_CONSOLE_LINES)log->dropped++;else log->count++;
 memcpy(log->lines[log->next],json,length);log->lines[log->next][length]=0;
 log->next=(log->next+1)%UDS_CONSOLE_LINES;log->sequence++;
}
/* What the printer reports about the running print. A new print, or another file, starts without it. */
static void uds_forget_job(uds_client *c){
 c->job_resets++;
 c->present&=~((UINT32_C(1)<<U_PRINT_PERCENT)|(UINT32_C(1)<<U_PROGRESS)|(UINT32_C(1)<<U_LAYER)|
     (UINT32_C(1)<<U_DURATION)|(UINT32_C(1)<<U_TOTAL_DURATION)|(UINT32_C(1)<<U_FILAMENT_USED));
}
/* The states Klipper keeps between two prints. Anything else, "paused" included, is not one. */
static int uds_idle_state(const char *state){
 return !strcmp(state,"standby")||!strcmp(state,"complete")||!strcmp(state,"cancelled")||!strcmp(state,"error");
}
/* Bounded substring search inside [hay, hay + hay_len) so non-NUL-terminated
 * buffers can never be read past their length. */
static const char *uds_find_bytes(const char *hay,size_t hay_len,const char *needle,size_t needle_len){
 if(!hay||!needle||!needle_len||needle_len>hay_len)return NULL;
 for(size_t i=0;i<=hay_len-needle_len;i++)
  if(hay[i]==needle[0]&&memcmp(hay+i,needle,needle_len)==0)return hay+i;
 return NULL;
}
/* Manual JSON pre-patch (runs ONLY after strict yyjson parsing fails):
 * Vendor printer notifications can carry invalid JSON escapes (e.g. \q) inside
 * report.message. Replacing just that string value with `null` and re-parsing
 * with yyjson preserves error_code/error_level alerts instead of silently
 * dropping hardware faults (see test_uds.c). */
static yyjson_doc *uds_parse_report_fallback(const char *json,size_t length,void *pool,size_t pool_len){
 const char *end=json+length;
 const char *report=uds_find_bytes(json,length,"\"report\"",8);
 if(!report)return NULL;
 const char *after_report=report+8;
 const char *msg=uds_find_bytes(after_report,(size_t)(end-after_report),"\"message\"",9);
 if(!msg)return NULL;
 const char *colon=memchr(msg+9,':',(size_t)(end-(msg+9)));if(!colon)return NULL;
 const char *q=colon+1;while(q<end&&isspace((unsigned char)*q))q++;
 if(q>=end||*q!='"')return NULL;
 const char *p=q+1;
 while(p<end){
  if(*p=='\\'){if(++p>=end)return NULL;}
  else if(*p=='"')break;
  p++;
 }
 if(p>=end||*p!='"')return NULL;
 size_t pre=(size_t)(q-json),post=(size_t)(end-(p+1));
 char *clean=malloc(pre+4+post+1);
 if(!clean)return NULL;
 memcpy(clean,json,pre);
 memcpy(clean+pre,"null",4);
 memcpy(clean+pre+4,p+1,post);
 clean[pre+4+post]=0;
 yyjson_doc *doc=cc2_json_parse_pool_or_heap(clean,pre+4+post,pool,pool_len);
 free(clean);
 return doc;
}
int uds_message(uds_client *c,const char *json,size_t length){
 c->parse_error="invalid_json";
 char pool[16384];
 yyjson_doc *doc=cc2_json_parse_pool_or_heap(json,length,pool,sizeof(pool));
 if(!doc)doc=uds_parse_report_fallback(json,length,pool,sizeof(pool));
 yyjson_val *root=doc?yyjson_doc_get_root(doc):NULL;
 if(!root||!yyjson_is_obj(root)){yyjson_doc_free(doc);return 0;}
 const char *method=cc2_json_str(root,"method");
 if((method&&!strcmp(method,"cc2_report"))||yyjson_obj_get(root,"report"))
  console_report(c,json,length);
 if(vendor_report(c,root)){yyjson_doc_free(doc);return 1;}
 double id=0;int initial=cc2_json_num(root,"id",&id)&&id==11;
 if(initial&&yyjson_obj_get(root,"error")){c->parse_error="subscription_error";yyjson_doc_free(doc);return 0;}
 yyjson_val *container=cc2_json_obj(root,initial?"result":"params");
 if(!initial){
  if(!method||strcmp(method,"cc2_status")){
   if(id==12){
    if(yyjson_obj_get(root,"error")){c->parse_error="heartbeat_error";yyjson_doc_free(doc);return 0;}
    if(cc2_json_obj(root,"result")){
     c->last_rx=now_mono();pe_observe(c->events,PE_NATIVE,NULL,NULL,-2);yyjson_doc_free(doc);return 1;
    }
    c->parse_error="invalid_heartbeat";yyjson_doc_free(doc);return 0;
   }
   /* Vendor reports and unrelated replies may share this socket. Ignore them
    * without refreshing telemetry or closing an otherwise healthy stream. */
   c->ignored_messages++;yyjson_doc_free(doc);return 1;
  }
 }
 c->parse_error="missing_container";
 if(!container){yyjson_doc_free(doc);return 0;}
 yyjson_val *status=cc2_json_obj(container,"status");double event;
 c->parse_error="missing_status_or_eventtime";
 if(!status||!cc2_json_num(container,"eventtime",&event)||event<0){yyjson_doc_free(doc);return 0;}
 int older=c->messages&&event<c->eventtime;
 if(older&&!initial){c->parse_error="out_of_order_event";yyjson_doc_free(doc);return 0;}
 struct timespec received=now_mono();
 /* Initial snapshots can follow an earlier notification with the same time. */
 yyjson_val *ps=cc2_json_obj(status,"print_stats");
 if(ps&&(!older||!c->have_filename)&&yyjson_obj_get(ps,"filename")){
  char filename[sizeof(c->filename)];
  int valid=filename_read(ps,filename,sizeof(filename));
  if(!valid||(c->have_filename&&strcmp(filename,c->filename))){
   uds_forget_job(c);
  }
  c->have_filename=valid;
  if(valid)strcpy(c->filename,filename);
 }
 /* Read actual MCU-facing state; never infer homing from a successful G28. */
 yyjson_val *head=cc2_json_obj(status,"toolhead");
 if(head&&(!older||!c->have_homed_axes)){
  const char *axes=cc2_json_str(head,"homed_axes");
  size_t count=axes?strlen(axes):4;
  int valid=count<=3;
  for(size_t i=0;valid&&i<count;i++){
   char axis=axes[i];
   if(!strchr("xyz",axis)||memchr(axes,axis,i))valid=0;
  }
  c->have_homed_axes=valid;
  if(valid){memcpy(c->homed_axes,axes,count);c->homed_axes[count]=0;}
 }
 yyjson_val *filament=cc2_json_obj(status,"filament_switch_sensor filament_sensor");
 if(filament&&(!older||!c->have_head_filament)){
  if(yyjson_obj_get(filament,"filament_detected")){
   int loaded=0;
   c->have_head_filament=cc2_json_bool(filament,"filament_detected",&loaded);
   if(c->have_head_filament)c->head_filament=loaded;
  }
 }
 yyjson_val *lamp=cc2_json_obj(status,"output_pin led_pin");
 double lamp_value;
 if(lamp&&(!older||!c->have_light)){
  c->light_binary=0;
  if(cc2_json_num(lamp,"value",&lamp_value)&&lamp_value>=0&&lamp_value<=1){
   if(c->have_light&&c->light!=(lamp_value>0))c->light_changes++;
   c->light_binary=lamp_value==0||lamp_value==1;
   c->light=lamp_value>0;c->have_light=1;
  }
 }
 char state[sizeof(c->print_state)];
 int explicit_state=ps&&word_read(ps,"state",state,sizeof(state));
 if(explicit_state&&(!older||!c->have_print_state)){
  /* A print starts when an idle state turns into "printing", also with the same file name: the layer,
   * times, progress and filament use of the print before must not be shown for it. The first state seen
   * after a (re)connection only tells where the print is; resuming from "paused" starts nothing. The
   * values this very message carries are read below and stay. */
  if(c->have_print_state&&!strcmp(state,"printing")&&uds_idle_state(c->print_state))uds_forget_job(c);
  strcpy(c->print_state,state);c->have_print_state=1;c->print_state_at=received;
 }
 /* print_progress is 0 after PrintStats::reset, even without M73.
  * Invalidate explicit resets, malformed fields and sentinels. An omitted
  * field in a delta leaves the last event for this job in place. */
 if(!older&&ps&&yyjson_obj_get(ps,"print_progress")){
  double percent;
  c->present&=~(UINT32_C(1)<<U_PRINT_PERCENT);
  if(cc2_json_num(ps,"print_progress",&percent)&&percent>0&&percent<=100&&percent==floor(percent)){
   c->values[U_PRINT_PERCENT]=percent;
   c->present|=UINT32_C(1)<<U_PRINT_PERCENT;
   c->motion_value_at[U_PRINT_PERCENT]=received;
  }
 }
 yyjson_val *bm=cc2_json_obj(status,"bed_mesh");
 char profile[sizeof(c->mesh_profile)];
 if(bm&&(!older||!c->have_mesh_profile)&&profile_read(bm,profile,sizeof(profile))){
  strcpy(c->mesh_profile,profile);c->have_mesh_profile=1;
 }
 for(size_t i=0;i<sizeof(fields)/sizeof(fields[0]);i++){
  yyjson_val *o=cc2_json_obj(status,fields[i].object);double v;
  if((!older||!(c->present&(UINT32_C(1)<<fields[i].field)))&&o&&cc2_json_num(o,fields[i].key,&v)&&v>=fields[i].min&&v<=fields[i].max){
   if(fields[i].field==U_MACHINE_SUB_STATUS){
    if(v!=floor(v))continue;
    unsigned long connection=c->connections+1;
    int state_resolves_stop=explicit_state&&(!strcmp(state,"printing")||
        !strcmp(state,"paused")||!strcmp(state,"standby"));
    if(v==CC2_STATUS_STOPPING ||
       ((cc2_stop_settled(v)||state_resolves_stop)&&
        (!older||c->stop_report.status!=CC2_STATUS_STOPPING||c->stop_report.native_connection!=connection))){
     cc2_note_stop_report(&c->stop_report,v,received);
     c->stop_report.native_connection=connection;
     c->stop_report_older=older;
    }
   }
   c->values[fields[i].field]=v;c->present|=UINT32_C(1)<<fields[i].field;
   c->motion_value_at[fields[i].field]=received;
   if(!older&&fields[i].field==U_CANVAS_CHANNEL)c->feed_channel_sample++;
  }
 }
 yyjson_val *g=cc2_json_obj(status,"gcode_move");
 if(g&&(!older||!(c->present&(UINT32_C(1)<<U_Z_OFFSET)))){
  yyjson_val *origin=yyjson_obj_get(g,"homing_origin");
  if(origin){
   c->present&=~(UINT32_C(1)<<U_Z_OFFSET);
   if(yyjson_is_arr(origin)){
    size_t count=yyjson_arr_size(origin);
    if(count==3||count==4){
     double vals[4]={0};int valid=1;
     for(size_t axis=0;axis<count;axis++){
      if(!cc2_json_val_num(yyjson_arr_get(origin,axis),&vals[axis])){valid=0;break;}
     }
     if(valid&&fabs(vals[2])<=10){c->values[U_Z_OFFSET]=vals[2];c->present|=UINT32_C(1)<<U_Z_OFFSET;}
    }
   }
  }
 }
 if(ps){
  yyjson_val *info=cc2_json_obj(ps,"info");double layer;
  if((!older||!(c->present&(UINT32_C(1)<<U_LAYER)))&&info&&cc2_json_num(info,"current_layer",&layer)&&layer>=0&&layer<=INT_MAX&&floor(layer)==layer){
   c->values[U_LAYER]=layer;c->present|=UINT32_C(1)<<U_LAYER;
  }
 }
 yyjson_val *x=cc2_json_obj(status,"exclude_object");
 if(x){
  exclude_value(x,"excluded_objects",'[',c->excluded_objects,sizeof(c->excluded_objects),&c->have_excluded_objects,older);
  exclude_value(x,"current_object",'"',c->current_object,sizeof(c->current_object),&c->have_current_object,older);
 }
 canvas_merge(c,status,older);
 if(!older){
  yyjson_val *dev=cc2_json_obj(status,"canvas_dev");
  yyjson_val *lite=dev?cc2_json_obj(dev,"canvas_lite"):NULL;
  int link=-1;
  if(lite&&canvas_int(lite,"connected",0,1,&link)){
   c->feed_link=link;c->feed_link_sample++;
  }
  if(c->events){
   int tray=-2;
   if(dev&&yyjson_obj_get(dev,"active_cid")&&!canvas_int(dev,"active_cid",-1,3,&tray))tray=-1;
   if(link==0||(c->feed_link_sample&&!c->feed_link))tray=-1;
   pe_observe(c->events,PE_NATIVE,explicit_state?state:NULL,NULL,tray);
  }
 }
 yyjson_doc_free(doc);
 if(!older)c->eventtime=event;
 c->messages++;c->last_rx=received;if(initial)c->ready=1;
 return 1;
}
void uds_init(uds_client *c){memset(c,0,sizeof(*c));c->fd=-1;}
void uds_close(uds_client *c){
 pe_disconnect(c->events,PE_NATIVE);
 if(c->fd>=0)close(c->fd);
 memset(&c->canvas,0,sizeof(c->canvas));
 c->fd=-1;c->ready=0;c->present=0;c->used=c->sent=0;c->have_filename=c->have_print_state=c->have_mesh_profile=0;
 c->have_excluded_objects=c->have_current_object=0;
 c->have_homed_axes=c->have_light=c->have_head_filament=0;
}
static void uds_disconnect(uds_client *c,const char *reason,int error){
 c->disconnects++;c->last_disconnect=reason;c->last_errno=error;uds_close(c);
}
int uds_fresh(const uds_client *c){return c->fd>=0&&c->ready&&elapsed(now_mono(),c->last_rx)<=5;}
int uds_value(const uds_client *c,enum uds_field field,double *out){
 if(!uds_fresh(c)||field<0||field>=U_FIELDS||!(c->present&(UINT32_C(1)<<field)))return 0;
 *out=c->values[field];return 1;
}
const char *uds_recent_print_state(const uds_client *c){
 return c->fd>=0&&c->have_print_state&&elapsed(now_mono(),c->print_state_at)<=5?c->print_state:NULL;
}
const char *uds_print_state(const uds_client *c){return uds_fresh(c)&&c->have_print_state?c->print_state:NULL;}
const char *uds_mesh_profile(const uds_client *c){return uds_fresh(c)&&c->have_mesh_profile?c->mesh_profile:NULL;}
void uds_tick(uds_client *c,const char *path){
 struct timespec now=now_mono();
 /* A delayed main-loop turn may leave a valid reply queued in the socket.
  * Consume the bounded nonblocking receive batch before declaring silence;
  * ignored/incomplete frames still cannot renew the five-second deadline. */
 if(c->fd>=0&&elapsed(now,c->last_rx)>5){
  uds_process(c);
  now=now_mono();
 }
 if(c->fd>=0&&elapsed(now,c->last_rx)>5)uds_disconnect(c,"receive_timeout",0);
 if(c->fd<0){
  if(c->retry.tv_sec&&elapsed(now,c->retry)<5)return;
  c->retry=now;
  struct sockaddr_un a;memset(&a,0,sizeof(a));a.sun_family=AF_UNIX;
  if(strlen(path)>=sizeof(a.sun_path))return;
  strcpy(a.sun_path,path);
  int fd=socket(AF_UNIX,SOCK_STREAM,0);if(fd<0)return;
  if(fcntl(fd,F_SETFL,O_NONBLOCK)<0||connect(fd,(struct sockaddr *)&a,sizeof(a))<0){close(fd);return;}
  c->fd=fd;c->last_rx=now;c->last_ping=now;c->messages=0;c->eventtime=0;c->connections++;
 }
 const char *selected=c->canvas_enabled?canvas_subscription:subscription;
 size_t selected_length=c->canvas_enabled?sizeof(canvas_subscription)-1:sizeof(subscription)-1;
 if(c->sent<selected_length){
  ssize_t n=send(c->fd,selected+c->sent,selected_length-c->sent,MSG_NOSIGNAL);
  if(n>0)c->sent+=(size_t)n;
  else if(n==0||(errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR))uds_disconnect(c,"subscribe_send",n<0?errno:0);
  return;
 }
 /* elegoo_printer keeps every request received on this socket in memory (about
  * 1.5 KB each), so a fixed two-second heartbeat exhausted the printer's RAM in
  * about 11 hours. Sensor noise keeps a healthy stream at about two notifications
  * per second even when idle, so only a stream silent for three seconds is probed.
  * The read-only info reply still distinguishes an unchanged cache from a dead
  * peer before the five-second receive timeout. */
 if(elapsed(now,c->last_rx)>=3&&elapsed(now,c->last_ping)>=2){
  ssize_t n=send(c->fd,heartbeat,sizeof(heartbeat)-1,MSG_NOSIGNAL);
  if(n!=(ssize_t)(sizeof(heartbeat)-1)){uds_disconnect(c,"heartbeat_send",n<0?errno:0);return;}
  c->last_ping=now;
 }
}
int uds_process(uds_client *c){
 /* Bound each turn so telemetry cannot starve HTTP/MQTT processing. */
 char buffer[4096];
 for(int turn=0;turn<4&&c->fd>=0;turn++){
  ssize_t n=recv(c->fd,buffer,sizeof(buffer),MSG_DONTWAIT);
  if(n<0){if(errno==EINTR)continue;if(errno==EAGAIN||errno==EWOULDBLOCK)return c->used==0;uds_disconnect(c,"receive_error",errno);return -1;}
  if(!n){uds_disconnect(c,"peer_closed",0);return -1;}
  for(ssize_t i=0;i<n;i++){
   if((unsigned char)buffer[i]==3){
    c->input[c->used]=0;
    if(!uds_message(c,c->input,c->used)){uds_disconnect(c,c->parse_error,0);return -1;}
    c->used=0;
   }else{
    if(c->used+1>=sizeof(c->input)){uds_disconnect(c,"frame_too_large",0);return -1;}
    c->input[c->used++]=buffer[i];
   }
  }
 }
 if(c->fd<0)return 1;
 /* Peek without consuming any more of this turn's budget. */
 ssize_t pending=recv(c->fd,buffer,1,MSG_DONTWAIT|MSG_PEEK);
 return !c->used&&pending<0&&(errno==EAGAIN||errno==EWOULDBLOCK);
}
int uds_job_matches(const uds_client *c,const char *filename){
 const char *file=c->filename;
 if(!strncmp(file,"local/",6))file+=6;
 return c->have_filename&&*file&&filename&&!strcmp(file,filename);
}
/* Match the live ELEGOO Home event (M73 P, already in percent). The
 * virtual SD fraction is a byte offset. Never use either to infer completion. */
int uds_job_progress(const uds_client *c,const char *filename,int fallback){
 double v;
 if(!uds_job_matches(c,filename))return fallback;
 const char *state=uds_print_state(c);
 if(state&&(!strcmp(state,"printing")||!strcmp(state,"paused"))&&
    uds_value(c,U_PRINT_PERCENT,&v)&&v>0&&v<=100&&v==floor(v))return (int)v;
 if(uds_value(c,U_PROGRESS,&v))return (int)(v*100);
 return fallback;
}
void uds_motion_light(const uds_client *c,mqtt_client *v){
 /* Receive order across both transports takes precedence over cached MQTT state. */
 /* An older subscription snapshot can establish a stop when it fills a
  * missing field. It can clear a stop from an earlier native connection,
  * while an MQTT stop or a stop from this connection needs a newer event. */
 if(cc2_report_after(c->stop_report.received,v->stop_report.received)&&
    (!c->stop_report_older||!mqtt_stopping(v)||c->stop_report.status==CC2_STATUS_STOPPING||
     (v->stop_report.native_connection&&v->stop_report.native_connection<c->stop_report.native_connection)))
  v->stop_report=c->stop_report;
 int canvas_length=uds_canvas_status(c,v->canvas_uds_snapshot,sizeof(v->canvas_uds_snapshot));
 v->canvas_uds_ready=canvas_length>0;
 v->canvas_uds_snapshot_len=canvas_length>0?(size_t)canvas_length:0;
 /* Stale or absent direct homing state must never authorize motion. */
 v->homed_axes[0]=0;
 if(uds_fresh(c)&&c->have_homed_axes)strcpy(v->homed_axes,c->homed_axes);
 if(uds_fresh(c)&&c->have_light)v->led_status=c->light;
 double channel=-2;
 v->canvas_direct_known=uds_fresh(c)&&c->have_head_filament&&c->have_print_state
  &&uds_value(c,U_CANVAS_CHANNEL,&channel)&&channel>=-1&&channel<=3&&channel==floor(channel);
 if(v->canvas_direct_known){
  v->canvas_direct_active=(int)channel;v->canvas_head_loaded=c->head_filament;
  v->canvas_direct_idle=!strcmp(c->print_state,"standby")||!strcmp(c->print_state,"complete")||!strcmp(c->print_state,"cancelled");
 }else v->canvas_direct_idle=0;
}
void uds_overlay(const uds_client *c,mqtt_client *v){
 double n;
#define SET(field,value,flag) if(uds_value(c,field,&n)){v->value=n;v->flag=1;}
 SET(U_ET,extruder_temp,have_extruder_temp) SET(U_EG,extruder_target,have_extruder_target)
 SET(U_BT,bed_temp,have_bed_temp) SET(U_BG,bed_target,have_bed_target)
 /* Preserve the legacy 0..255 fan scale consumed by existing UI code. */
#define FAN(field,value,flag) if(uds_value(c,field,&n)){v->value=n*255;v->flag=1;}
 FAN(U_CF,controller_fan,have_controller_fan) FAN(U_HF,heater_fan,have_heater_fan)
 FAN(U_PF,part_fan,have_part_fan)
 /* fan1 physical identity is not yet verified; expose it only in /api/uds. */
#undef FAN
#undef SET
 /* MQTT retains job identity/state and safety authority in this first stage.
  * Overlay job counters only when both sources agree on the active file. */
 if(uds_job_matches(c,v->filename)){
  if(uds_value(c,U_LAYER,&n))v->current_layer=(int)n;
  v->progress=uds_job_progress(c,v->filename,v->progress);
  if(uds_value(c,U_DURATION,&n))v->print_duration=(long)n;
 }
}
/* Writes the subscribed exclude_object state as an objects/query reply, so a
 * dashboard polling it sends no request to the printer. Returns its length, or
 * -1 while the stream is stale or has not reported both values. */
int uds_exclude_status(const uds_client *c,char *out,size_t cap){
 if(!uds_fresh(c)||!c->have_excluded_objects||!c->have_current_object)return -1;
 int n=snprintf(out,cap,"{\"result\":{\"status\":{\"exclude_object\":{\"excluded_objects\":%s,\"current_object\":%s}}}}",
  c->excluded_objects,c->current_object);
 return n>0&&(size_t)n<cap?n:-1;
}

int uds_canvas_available(const uds_client *c){
 const uds_canvas *v=&c->canvas;
 if(!c->canvas_enabled||!uds_fresh(c)||!v->valid||v->present!=CC_ALL)return 0;
 if(v->active_did!=-1&&v->active_did!=v->did)return 0;
 for(int i=0;i<4;i++)if(v->slots[i].present!=CS_ALL)return 0;
 return 1;
}
int uds_canvas_status(const uds_client *c,char *out,size_t cap){
 if(!uds_canvas_available(c))return 0;
 const uds_canvas *v=&c->canvas;size_t used=0;
#define CWRITE(...) do {int n=snprintf(out+used,cap-used,__VA_ARGS__);if(n<0||(size_t)n>=cap-used)return -1;used+=(size_t)n;} while(0)
 CWRITE("{\"result\":{\"canvas_info\":{\"active_canvas_id\":%d,\"active_tray_id\":%d,\"auto_refill\":%s,\"canvas_list\":[{\"canvas_id\":%d,\"connected\":%d,\"tray_list\":[",
  v->active_did,v->active_cid,v->auto_refill?"true":"false",v->did,v->connected);
 for(int i=0;i<4;i++){
  const uds_canvas_slot *s=&v->slots[i];
  CWRITE("%s{\"tray_id\":%d,\"status\":%d,\"brand\":%s,\"filament_code\":%s,\"filament_name\":%s,\"filament_type\":%s,\"filament_color\":%s,\"min_nozzle_temp\":%.6g,\"max_nozzle_temp\":%.6g}",
   i?",":"",s->cid,s->status,s->brand,s->code,s->name,s->type,s->color,s->min_temp,s->max_temp);
 }
 CWRITE("]}]}}}");
#undef CWRITE
 return (int)used;
}
