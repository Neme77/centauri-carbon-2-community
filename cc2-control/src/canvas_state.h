#ifndef CC2_CANVAS_STATE_H
#define CC2_CANVAS_STATE_H
#include "mqtt.h"
#include "cc2_json.h"
#include <time.h>
enum canvas_slot_kind { CV_UNKNOWN,CV_EMPTY,CV_PRESENT,CV_LOADED,CV_TRANSITION };
enum canvas_reason { CR_NONE,CR_UNAVAILABLE,CR_EMPTY,CR_BUSY,CR_HEAD_OCCUPIED,CR_NOT_LOADED,CR_ALREADY_LOADED,CR_TRANSITION,CR_UNASSIGNED_HEAD };
typedef struct {int state,load,unload,reason_load,reason_unload;} canvas_slot_view;
static inline const char *canvas_kind_name(int state) {
 static const char *names[]={"unknown","empty","present","loaded","transition"};
 return state>=0&&state<=CV_TRANSITION?names[state]:names[0];
}
static inline const char *canvas_reason_name(int reason) {
 static const char *names[]={"none","unavailable","empty","busy","head_occupied","not_loaded","already_loaded","transition","unassigned_head"};
 return reason>=0&&reason<=CR_UNASSIGNED_HEAD?names[reason]:names[1];
}
/* MQTT Canvas is a retained delta cache within one live session; the existing
 * disconnect path clears it. The opt-in UDS variant uses a separate normalized
 * read cache; connection, freshness, head and native command guards stay unchanged.
 */
static inline int canvas_source_valid(const mqtt_client *m) {
 time_t now=time(NULL);size_t snapshot_length;
 (void)mqtt_canvas_snapshot(m,&snapshot_length);
 return m->connected&&m->registered&&m->last_message>0&&now>=m->last_message&&now-m->last_message<=30
   &&snapshot_length>0&&snapshot_length<sizeof(m->canvas_snapshot)
   &&m->canvas_direct_known;
}
/* Parse only the connected module and exact tray id. Missing/duplicate entries
 * are unknown, never inferred to be empty. Values from material strings cannot
 * masquerade as top-level status fields.
 */
static inline int canvas_reported_status(const mqtt_client *m,int slot) {
 size_t length;const char *p=mqtt_canvas_snapshot(m,&length);
 if(slot<0||slot>3||!length)return -1;
 char pool[16384];
 yyjson_doc *doc=cc2_json_parse_pool(p,length,pool,sizeof(pool));
 if(!doc)doc=cc2_json_parse(p,length);
 yyjson_val *root=doc?yyjson_doc_get_root(doc):NULL;
 yyjson_val *result=root?cc2_json_obj(root,"result"):NULL;
 yyjson_val *info=result?cc2_json_obj(result,"canvas_info"):NULL;
 yyjson_val *list=info?cc2_json_arr(info,"canvas_list"):NULL;
 if(!list){yyjson_doc_free(doc);return -1;}
 int found=-1,modules=0;
 size_t idx,max;yyjson_val *mod;
 yyjson_arr_foreach(list,idx,max,mod){
  if(!yyjson_is_obj(mod)){yyjson_doc_free(doc);return -1;}
  double connected;
  if(cc2_json_num(mod,"connected",&connected)&&connected==1){
   if(++modules!=1){yyjson_doc_free(doc);return -1;}
   yyjson_val *trays=cc2_json_arr(mod,"tray_list");
   if(!trays){yyjson_doc_free(doc);return -1;}
   size_t tidx,tmax;yyjson_val *t;
   yyjson_arr_foreach(trays,tidx,tmax,t){
    if(!yyjson_is_obj(t)){yyjson_doc_free(doc);return -1;}
    double id,value;
    if(cc2_json_num(t,"tray_id",&id)&&id==slot){
     if(found!=-1||!cc2_json_num(t,"status",&value)||value<0||value>2||value!=floor(value)){yyjson_doc_free(doc);return -1;}
     found=(int)value;
    }
   }
  }
 }
 yyjson_doc_free(doc);
 return found;
}
/* Explicit native-load recovery is separate from ordinary Load/Unload.
 * A lost head/channel association is not an empty head or a completed load. */
static inline int canvas_recovery_load_allowed(const mqtt_client *m,int slot) {
 time_t now=time(NULL);
 if(!canvas_source_valid(m)||now-m->last_message>15||!m->have_machine_status||mqtt_effective_status(m)!=1||
    !m->canvas_direct_idle||m->canvas_direct_active!=-1||!m->canvas_head_loaded||
    canvas_reported_status(m,slot)!=1)return 0;
 /* An incomplete tray set or a reported loaded channel is another ambiguity. */
 for(int i=0;i<4;i++){int status=canvas_reported_status(m,i);if(status!=0&&status!=1)return 0;}
 return 1;
}
static inline canvas_slot_view canvas_slot_policy(const mqtt_client *m,int slot) {
 canvas_slot_view v={CV_UNKNOWN,0,0,CR_UNAVAILABLE,CR_UNAVAILABLE};
 if(!canvas_source_valid(m))return v;
 int status=canvas_reported_status(m,slot),active=m->canvas_direct_active,head=m->canvas_head_loaded;
 if(status<0||active<-1||active>3)return v;
 if((head&&active==-1)||(!head&&active!=-1)){
  /* Distinguish a head-presence report without a known Canvas channel. This
   * can occur after reboot with filament still in the head. It does not prove
   * which slot feeds the head (or rule out external filament). Keep both
   * commands blocked; the new reason only enables accurate recovery guidance. */
  v.state=CV_TRANSITION;v.reason_load=v.reason_unload=head?CR_UNASSIGNED_HEAD:CR_TRANSITION;return v;
 }
 if(status==0&&active!=slot)v.state=CV_EMPTY;
 else if(status==1&&active!=slot)v.state=CV_PRESENT;
 else if(status==2&&active==slot&&head)v.state=CV_LOADED;
 else {v.state=CV_TRANSITION;v.reason_load=v.reason_unload=CR_TRANSITION;return v;}
 if(!m->have_machine_status||mqtt_effective_status(m)!=1||!m->canvas_direct_idle){
  v.reason_load=v.reason_unload=CR_BUSY;return v;
 }
 if(v.state==CV_EMPTY){v.reason_load=v.reason_unload=CR_EMPTY;return v;}
 if(v.state==CV_LOADED){v.unload=1;v.reason_unload=CR_NONE;v.reason_load=CR_ALREADY_LOADED;return v;}
 v.reason_unload=CR_NOT_LOADED;
 if(active==-1&&!head){v.load=1;v.reason_load=CR_NONE;}
 else v.reason_load=CR_HEAD_OCCUPIED;
 return v;
}
#endif
