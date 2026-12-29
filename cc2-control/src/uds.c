#include "uds.h"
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
static const char *json_string_end(const char *p,const char *end){
    for(++p;p<end;++p){
        if(*p=='\\'){if(++p>=end)return NULL;}
        else if(*p=='"')return p+1;
    }
    return NULL;
}

static const char *json_container_end(const char *p,const char *end){
    int depth=0;
    while(p<end){
        if(*p=='"'){p=json_string_end(p,end);if(!p)return NULL;continue;}
        if(*p=='{'||*p=='[')depth++;
        else if((*p=='}'||*p==']')&&--depth==0)return p+1;
        p++;
    }
    return NULL;
}

static const char *json_skip_space(const char *p,const char *end){
    while(p<end&&isspace((unsigned char)*p))p++;
    return p;
}

/* Returns the start of the value of a top-level member of the object [obj,end). */
static const char *json_member(const char *obj,const char *end,const char *key){
    size_t key_len=strlen(key);
    const char *p=obj+1;
    while(1){
        p=json_skip_space(p,end);
        if(p<end&&*p==',')p=json_skip_space(p+1,end);
        if(p>=end||*p!='"')return NULL;
        const char *key_end=json_string_end(p,end);if(!key_end)return NULL;
        int match=(size_t)(key_end-p-2)==key_len&&memcmp(p+1,key,key_len)==0;
        p=json_skip_space(key_end,end);
        if(p>=end||*p!=':')return NULL;
        p=json_skip_space(p+1,end);
        if(p>=end)return NULL;
        if(match)return p;
        if(*p=='{'||*p=='[')p=json_container_end(p,end);
        else if(*p=='"')p=json_string_end(p,end);
        else while(p<end&&*p!=','&&*p!='}')p++;
        if(!p)return NULL;
    }
}

static const char *json_member_object(const char *obj,const char *end,const char *key,char open,const char **value_end){
    const char *value=json_member(obj,end,key);
    if(!value||*value!=open)return NULL;
    *value_end=json_container_end(value,end);
    return *value_end?value:NULL;
}

/* Canvas has a small typed cache. A malformed/incomplete view falls back to MQTT;
 * a missing member in a delta retains its previous value, including empty slots. */
enum { CS_CID=1,CS_STATUS=2,CS_BRAND=4,CS_CODE=8,CS_NAME=16,CS_TYPE=32,
       CS_COLOR=64,CS_MIN=128,CS_MAX=256,CS_ALL=511 };
enum { CC_TYPE=1,CC_ACTIVE_DID=2,CC_ACTIVE_CID=4,CC_REFILL=8,CC_DID=16,
       CC_CONNECTED=32,CC_ALL=63 };
static int canvas_literal(const char *o,const char *e,const char *key,char *out,size_t cap){
 const char *p=json_member(o,e,key);if(!p||*p!='"')return 0;
 const char *q=json_string_end(p,e);if(!q||(size_t)(q-p)>=cap)return 0;
 for(const char *r=p+1;r<q-1;r++){
  if((unsigned char)*r<32)return 0;
  if(*r=='\\'){
   r++;if(r>=q-1)return 0;
   if(*r=='u'){for(int i=0;i<4;i++){r++;if(r>=q-1||!isxdigit((unsigned char)*r))return 0;}}
   else if(!strchr("\"\\/bfnrt",*r))return 0;
  }
 }
 memcpy(out,p,(size_t)(q-p));out[q-p]=0;return 1;
}
static int numeric(const char *o,const char *e,const char *key,double *out);
static int canvas_int(const char *o,const char *e,const char *key,int low,int high,int *out){
 double v;if(!numeric(o,e,key,&v)||v<low||v>high||floor(v)!=v)return 0;
 *out=(int)v;return 1;
}
static int canvas_temp(const char *o,const char *e,const char *key,double *out){
 const char *p=json_member(o,e,key);if(!p)return 0;
 double value;
 if(*p=='"'){
  char text[68];if(!canvas_literal(o,e,key,text,sizeof(text)))return 0;
  size_t length=strlen(text);text[length-1]=0;
  const char *start=text+1;if(!*start){*out=0;return 1;}
  char *q;errno=0;value=strtod(start,&q);
  if(q==start||errno||!isfinite(value))return 0;
  while(isspace((unsigned char)*q))q++;
  if(*q&&strcmp(q,"\xe2\x84\x83")&&strcmp(q,"\\u2103")&&strcmp(q,"C")&&strcmp(q,"\xc2\xb0" "C"))return 0;
 }else if(!numeric(o,e,key,&value))return 0;
 if(value<0||value>1000)return 0;
 *out=value;return 1;
}
static int canvas_color(const char *o,const char *e,char *out,size_t cap){
 char text[32];if(!canvas_literal(o,e,"color",text,sizeof(text)))return 0;
 if(!strcmp(text,"\"\"")){snprintf(out,cap,"\"\"");return 1;}
 size_t length=strlen(text);const char *hex=NULL;
 if(length==10&&text[1]=='0'&&(text[2]=='x'||text[2]=='X'))hex=text+3;
 if(length==9&&text[1]=='#')hex=text+2;
 if(!hex)return 0;
 for(int i=0;i<6;i++)if(!isxdigit((unsigned char)hex[i]))return 0;
 if(cap<10)return 0;
 out[0]='"';out[1]='#';for(int i=0;i<6;i++)out[i+2]=(char)toupper((unsigned char)hex[i]);
 out[8]='"';out[9]=0;return 1;
}
static int canvas_slot_merge(uds_canvas_slot *s,const char *o,const char *e,int slot,int older){
 int value;
 if((!older||!(s->present&CS_CID))&&json_member(o,e,"cid")){if(!canvas_int(o,e,"cid",slot,slot,&value))return 0;s->cid=value;s->present|=CS_CID;}
 if((!older||!(s->present&CS_STATUS))&&json_member(o,e,"status")){if(!canvas_int(o,e,"status",0,255,&value))return 0;s->status=value;s->present|=CS_STATUS;}
 const char *fe,*f=json_member_object(o,e,"filament",'{',&fe);
 if(json_member(o,e,"filament")&&!f)return 0;
 if(!f)return 1;
#define CSTRING(key,member,flag) do {if((!older||!(s->present&flag))&&json_member(f,fe,key)){if(!canvas_literal(f,fe,key,s->member,sizeof(s->member)))return 0;s->present|=flag;}} while(0)
 CSTRING("manufacturer",brand,CS_BRAND);CSTRING("code",code,CS_CODE);
 CSTRING("detailed_type",name,CS_NAME);CSTRING("type",type,CS_TYPE);
#undef CSTRING
 if((!older||!(s->present&CS_COLOR))&&json_member(f,fe,"color")){if(!canvas_color(f,fe,s->color,sizeof(s->color)))return 0;s->present|=CS_COLOR;}
 if((!older||!(s->present&CS_MIN))&&json_member(f,fe,"nozzle_min_temp")){if(!canvas_temp(f,fe,"nozzle_min_temp",&s->min_temp))return 0;s->present|=CS_MIN;}
 if((!older||!(s->present&CS_MAX))&&json_member(f,fe,"nozzle_max_temp")){if(!canvas_temp(f,fe,"nozzle_max_temp",&s->max_temp))return 0;s->present|=CS_MAX;}
 if((s->present&(CS_MIN|CS_MAX))==(CS_MIN|CS_MAX)&&s->min_temp>s->max_temp)return 0;
 return 1;
}
static void canvas_merge(uds_client *c,const char *status,const char *end,int older){
 if(!c->canvas_enabled)return;
 if(older&&c->ready)return;
 if(older&&c->canvas.revision&&!c->canvas.valid)return;
 const char *ce,*o=json_member_object(status,end,"canvas_dev",'{',&ce);
 if(!json_member(status,end,"canvas_dev"))return;
 if(!o){if(!older)memset(&c->canvas,0,sizeof(c->canvas));return;}
 /* Older initial replies fill missing members without replacing newer delta data. */
 uds_canvas *v=&c->canvas;int valid=1,value;
 if((!older||!(v->present&CC_TYPE))&&json_member(o,ce,"type")){
  char type[24];if(!canvas_literal(o,ce,"type",type,sizeof(type))||strcmp(type,"\"lite\""))valid=0;
  else v->present|=CC_TYPE;
 }
#define CINT(key,member,flag,low,high) do {if((!older||!(v->present&flag))&&json_member(o,ce,key)){if(!canvas_int(o,ce,key,low,high,&value))valid=0;else {v->member=value;v->present|=flag;}}} while(0)
 CINT("active_did",active_did,CC_ACTIVE_DID,-1,31);
 CINT("active_cid",active_cid,CC_ACTIVE_CID,-1,3);
 CINT("auto_plug_in_enable",auto_refill,CC_REFILL,0,1);
#undef CINT
 const char *le,*lite=json_member_object(o,ce,"canvas_lite",'{',&le);
 if(older&&lite&&(v->present&CC_DID)&&json_member(lite,le,"did")&&
    (!canvas_int(lite,le,"did",0,31,&value)||value!=v->did))return;
 if(json_member(o,ce,"canvas_lite")&&!lite)valid=0;
 if(lite){
  if((!older||!(v->present&CC_DID))&&json_member(lite,le,"did")){if(!canvas_int(lite,le,"did",0,31,&value))valid=0;else {if((v->present&CC_DID)&&v->did!=value){memset(v->slots,0,sizeof(v->slots));v->present&=~CC_CONNECTED;}v->did=value;v->present|=CC_DID;}}
  if((!older||!(v->present&CC_CONNECTED))&&json_member(lite,le,"connected")){if(!canvas_int(lite,le,"connected",0,1,&value))valid=0;else {v->connected=value;v->present|=CC_CONNECTED;}}
  static const char *const channel_keys[]={"channels0","channels1","channels2","channels3"};
  for(int i=0;i<4;i++){
   const char *key=channel_keys[i];const char *se,*slot=json_member_object(lite,le,key,'{',&se);
   if(json_member(lite,le,key)&&(!slot||!canvas_slot_merge(&v->slots[i],slot,se,i,older)))valid=0;
  }
 }
 if(!valid){v->present=0;for(int i=0;i<4;i++)v->slots[i].present=0;v->valid=0;return;}
 v->valid=1;v->revision++;
}

static int numeric(const char *o,const char *e,const char *key,double *out){
 const char *p=json_member(o,e,key);if(!p||(!isdigit((unsigned char)*p)&&*p!='-'))return 0;
 char *q;errno=0;double v=strtod(p,&q);
 if(q==p||q>e||errno||!isfinite(v))return 0;
 q=(char *)json_skip_space(q,e);if(q<e&&*q!=','&&*q!='}')return 0;
 *out=v;return 1;
}
static int filename_read(const char *o,const char *e,char *out,size_t cap){
 const char *p=json_member(o,e,"filename");if(!p||*p!='"')return 0;
 const char *end=json_string_end(p,e);if(!end)return 0;
 size_t n=0;for(p++;p<end-1;p++){
  unsigned char ch=(unsigned char)*p;
  if(ch=='\\'){
   if(++p>=end-1)return 0;
   ch=(unsigned char)*p;
   /* Unsupported escapes cannot accidentally match another active file. */
   if(ch!='"'&&ch!='\\'&&ch!='/')return 0;
  }
  if(ch<32||n+1>=cap)return 0;
  out[n++]=(char)ch;
 }
 out[n]=0;return 1;
}
/* bed_mesh.profile_name: empty after BED_MESH_CLEAR, else a profile such as
 * default, ADAPTIVE or cc2_<id>. Other characters or longer names are ignored. */
static int profile_read(const char *o,const char *e,char *out,size_t cap){
 const char *p=json_member(o,e,"profile_name");if(!p||*p!='"')return 0;
 const char *end=json_string_end(p,e);if(!end)return 0;
 size_t n=0;
 for(p++;p<end-1;p++){if(!(isalnum((unsigned char)*p)||*p=='_'||*p=='-')||n+1>=cap)return 0;out[n++]=*p;}
 out[n]=0;return 1;
}
/* A short lowercase word, such as print_stats.state; anything else is ignored. */
static int word_read(const char *o,const char *e,const char *key,char *out,size_t cap){
 const char *p=json_member(o,e,key);if(!p||*p!='"')return 0;
 const char *end=json_string_end(p,e);if(!end)return 0;
 size_t n=0;
 for(p++;p<end-1;p++){if(!((*p>='a'&&*p<='z')||*p=='_')||n+1>=cap)return 0;out[n++]=*p;}
 out[n]=0;return n>0;
}
/* Keeps one exclude_object value as raw JSON, an array or string (open) or null,
 * so /api/exclude-objects can repeat it without querying the printer. A value
 * that does not fit is forgotten, which sends that route back to its query. */
static void exclude_value(const char *o,const char *e,const char *key,char open,char *out,size_t cap,int *have,int older){
 const char *v=json_member(o,e,key),*end=NULL;
 if(!v||(older&&*have))return;
 if(*v==open)end=open=='['?json_container_end(v,e):json_string_end(v,e);
 else if(e-v>=4&&!memcmp(v,"null",4))end=v+4;
 size_t n=end?(size_t)(end-v):0;
 if(!end||n>=cap){*have=0;return;}
 memcpy(out,v,n);out[n]=0;*have=1;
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
/* Preserve a bounded JSON string without decoding Unicode. Reject invalid escapes
 * and controls before reflecting it in an API response; oversize text becomes null. */
static void report_text(const char *o,const char *end,char *out,size_t cap){
 strcpy(out,"null");
 const char *v=json_member(o,end,"message");
 if(!v||*v!='"')return;
 const char *e=json_string_end(v,end);
 if(!e||(size_t)(e-v)>=cap)return;
 for(const char *p=v+1;p<e-1;p++){
  if((unsigned char)*p<32)return;
  if(*p!='\\')continue;
  if(++p>=e-1)return;
  if(*p=='u'){
   for(int i=0;i<4;i++)if(++p>=e-1||!isxdigit((unsigned char)*p))return;
  }else if(!strchr("\"\\/bfnrt",*p))return;
 }
 memcpy(out,v,(size_t)(e-v));out[e-v]=0;
}
static int vendor_report(uds_client *c,const char *root,const char *end){
 const char *e;const char *o=json_member_object(root,end,"report",'{',&e);
 double code,level;
 if(!o||!numeric(o,e,"error_code",&code)||code<0||code>INT_MAX||floor(code)!=code||
    !numeric(o,e,"error_level",&level)||level<0||level>3||floor(level)!=level)return 0;
 /* Ordinary successful output must not overwrite the last warning/error.
  * RESUME (3) is a new event, not a guaranteed global fault clearance. */
 if(code==0&&level==0)return 1;
 char text[sizeof(c->report_message)];report_text(o,e,text,sizeof(text));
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
int uds_message(uds_client *c,const char *json,size_t length){
 const char *end=json+length,*root=json_skip_space(json,end),*ce,*se;
 c->parse_error="invalid_json";
 if(root>=end||*root!='{'||json_container_end(root,end)!=end)return 0;
 const char *method=json_member(root,end,"method");
 if((method&&end-method>=12&&!memcmp(method,"\"cc2_report\"",12))||json_member(root,end,"report"))
  console_report(c,json,length);
 if(vendor_report(c,root,end))return 1;
 double id=0;int initial=numeric(root,end,"id",&id)&&id==11;
 if(initial&&json_member(root,end,"error")){c->parse_error="subscription_error";return 0;}
 const char *container=json_member_object(root,end,initial?"result":"params",'{',&ce);
 if(!initial){
  const char *m=json_member(root,end,"method");
  if(!m||end-m<12||memcmp(m,"\"cc2_status\"",12)){
   if(id==12){
    if(json_member(root,end,"error")){c->parse_error="heartbeat_error";return 0;}
    if(json_member_object(root,end,"result",'{',&ce)){
     c->last_rx=now_mono();pe_observe(c->events,PE_NATIVE,NULL,NULL,-2);return 1;
    }
    c->parse_error="invalid_heartbeat";return 0;
   }
   /* Vendor reports and unrelated replies may share this socket. Ignore them
    * without refreshing telemetry or closing an otherwise healthy stream. */
   c->ignored_messages++;return 1;
  }
 }
 c->parse_error="missing_container";
 if(!container)return 0;
 const char *status=json_member_object(container,ce,"status",'{',&se);double event;
 c->parse_error="missing_status_or_eventtime";
 if(!status||!numeric(container,ce,"eventtime",&event)||event<0)return 0;
 int older=c->messages&&event<c->eventtime;
 if(older&&!initial){c->parse_error="out_of_order_event";return 0;}
 struct timespec received=now_mono();
 /* Initial snapshots can follow an earlier notification with the same time. */
 const char *pe=NULL;const char *ps=json_member_object(status,se,"print_stats",'{',&pe);
 if(ps&&(!older||!c->have_filename)&&json_member(ps,pe,"filename")){
  char filename[sizeof(c->filename)];
  int valid=filename_read(ps,pe,filename,sizeof(filename));
  if(!valid||(c->have_filename&&strcmp(filename,c->filename))){
   uds_forget_job(c);
  }
  c->have_filename=valid;
  if(valid)strcpy(c->filename,filename);
 }
 /* Read actual MCU-facing state; never infer homing from a successful G28. */
 const char *he;const char *head=json_member_object(status,se,"toolhead",'{',&he);
 if(head&&(!older||!c->have_homed_axes)){
  const char *axes=json_member(head,he,"homed_axes");
  const char *ae=axes&&*axes=='"'?json_string_end(axes,he):NULL;
  size_t count=ae?(size_t)(ae-axes-2):4;
  int valid=count<=3;
  for(size_t i=0;valid&&i<count;i++){
   char axis=axes[i+1];
   if(!strchr("xyz",axis)||memchr(axes+1,axis,i))valid=0;
  }
  c->have_homed_axes=valid;
  if(valid){memcpy(c->homed_axes,axes+1,count);c->homed_axes[count]=0;}
 }
 const char *fe;const char *filament=json_member_object(status,se,"filament_switch_sensor filament_sensor",'{',&fe);
 if(filament&&(!older||!c->have_head_filament)){
  const char *value=json_member(filament,fe,"filament_detected");
  if(value){
   const char *after=NULL;int loaded=0;
   if(fe-value>=4&&!memcmp(value,"true",4)){after=value+4;loaded=1;}
   else if(fe-value>=5&&!memcmp(value,"false",5))after=value+5;
   if(after)after=json_skip_space(after,fe);
   c->have_head_filament=after&&after<fe&&(*after==','||*after=='}');
   if(c->have_head_filament)c->head_filament=loaded;
  }
 }
 const char *le;const char *lamp=json_member_object(status,se,"output_pin led_pin",'{',&le);
 double lamp_value;
 if(lamp&&(!older||!c->have_light)){
  c->light_binary=0;
  if(numeric(lamp,le,"value",&lamp_value)&&lamp_value>=0&&lamp_value<=1){
   if(c->have_light&&c->light!=(lamp_value>0))c->light_changes++;
   c->light_binary=lamp_value==0||lamp_value==1;
   c->light=lamp_value>0;c->have_light=1;
  }
 }
 char state[sizeof(c->print_state)];
 int explicit_state=ps&&word_read(ps,pe,"state",state,sizeof(state));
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
 if(!older&&ps&&json_member(ps,pe,"print_progress")){
  double percent;
  c->present&=~(UINT32_C(1)<<U_PRINT_PERCENT);
  if(numeric(ps,pe,"print_progress",&percent)&&percent>0&&percent<=100&&percent==floor(percent)){
   c->values[U_PRINT_PERCENT]=percent;
   c->present|=UINT32_C(1)<<U_PRINT_PERCENT;
   c->motion_value_at[U_PRINT_PERCENT]=received;
  }
 }
 const char *be;const char *bm=json_member_object(status,se,"bed_mesh",'{',&be);
 char profile[sizeof(c->mesh_profile)];
 if(bm&&(!older||!c->have_mesh_profile)&&profile_read(bm,be,profile,sizeof(profile))){
  strcpy(c->mesh_profile,profile);c->have_mesh_profile=1;
 }
 for(size_t i=0;i<sizeof(fields)/sizeof(fields[0]);i++){
  const char *oe;const char *o=json_member_object(status,se,fields[i].object,'{',&oe);double v;
  if((!older||!(c->present&(UINT32_C(1)<<fields[i].field)))&&o&&numeric(o,oe,fields[i].key,&v)&&v>=fields[i].min&&v<=fields[i].max){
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
 const char *ge;const char *g=json_member_object(status,se,"gcode_move",'{',&ge);
 if(g&&(!older||!(c->present&(UINT32_C(1)<<U_Z_OFFSET)))){
  const char *p=json_member(g,ge,"homing_origin");
  if(p){
   c->present&=~(UINT32_C(1)<<U_Z_OFFSET);
   if(*p=='['){
    double z=0;int valid=1;p++;
    for(int axis=0;axis<3;axis++){
     p=json_skip_space(p,ge);char *q;errno=0;z=strtod(p,&q);
     if(q==p||q>=ge||errno||!isfinite(z)){valid=0;break;}
     p=json_skip_space(q,ge);
     if(axis<2){if(p>=ge||*p!=','){valid=0;break;}p++;}
     else if(p>=ge||(*p!=','&&*p!=']'))valid=0;
    }
    if(valid&&*p==','){
     p=json_skip_space(p+1,ge);char *q;errno=0;double e=strtod(p,&q);
     if(q==p||q>=ge||errno||!isfinite(e))valid=0;
     else{p=json_skip_space(q,ge);if(p>=ge||*p!=']')valid=0;}
    }
    if(valid&&fabs(z)<=10){c->values[U_Z_OFFSET]=z;c->present|=UINT32_C(1)<<U_Z_OFFSET;}
   }
  }
 }
 if(ps){
  const char *ie;const char *info=json_member_object(ps,pe,"info",'{',&ie);double layer;
  if((!older||!(c->present&(UINT32_C(1)<<U_LAYER)))&&info&&numeric(info,ie,"current_layer",&layer)&&layer>=0&&layer<=INT_MAX&&floor(layer)==layer){
   c->values[U_LAYER]=layer;c->present|=UINT32_C(1)<<U_LAYER;
  }
 }
 const char *xe;const char *x=json_member_object(status,se,"exclude_object",'{',&xe);
 if(x){
  exclude_value(x,xe,"excluded_objects",'[',c->excluded_objects,sizeof(c->excluded_objects),&c->have_excluded_objects,older);
  exclude_value(x,xe,"current_object",'"',c->current_object,sizeof(c->current_object),&c->have_current_object,older);
 }
 canvas_merge(c,status,se,older);
 if(!older){
  const char *de,*le2;
  const char *dev=json_member_object(status,se,"canvas_dev",'{',&de);
  const char *lite=dev?json_member_object(dev,de,"canvas_lite",'{',&le2):NULL;
  int link=-1;
  if(lite&&canvas_int(lite,le2,"connected",0,1,&link)){
   c->feed_link=link;c->feed_link_sample++;
  }
  if(c->events){
   int tray=-2;
   if(dev&&json_member(dev,de,"active_cid")&&!canvas_int(dev,de,"active_cid",-1,3,&tray))tray=-1;
   if(link==0||(c->feed_link_sample&&!c->feed_link))tray=-1;
   pe_observe(c->events,PE_NATIVE,explicit_state?state:NULL,NULL,tray);
  }
 }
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
