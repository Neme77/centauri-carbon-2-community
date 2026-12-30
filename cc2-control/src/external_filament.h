#ifndef CC2_EXTERNAL_FILAMENT_H
#define CC2_EXTERNAL_FILAMENT_H
#include "thermal_limits.h"
#include "cc2_json.h"
typedef struct {int disconnected,idle,native_idle,active_channel,have_sensor,filament_detected;double temperature;const char *filament,*filament_end;char filament_buf[2048];} external_readback;
static inline int external_parse(const char *json,size_t length,external_readback *out){
    memset(out,0,sizeof(*out));if(!json||!length||length>8192)return 0;
    char pool[16384];
    yyjson_doc *doc=cc2_json_parse_pool(json,length,pool,sizeof(pool));
    if(!doc)doc=cc2_json_parse(json,length);
    yyjson_val *root=doc?yyjson_doc_get_root(doc):NULL;
    if(!root||!yyjson_is_obj(root)||yyjson_obj_get(root,"error")){yyjson_doc_free(doc);return 0;}
    yyjson_val *result=cc2_json_obj(root,"result");
    yyjson_val *status=result?cc2_json_obj(result,"status"):NULL;
    yyjson_val *canvas=status?cc2_json_obj(status,"canvas_dev"):NULL;
    yyjson_val *lite=canvas?cc2_json_obj(canvas,"canvas_lite"):NULL;
    double connected,active;
    if(!lite||!cc2_json_num(lite,"connected",&connected)||(connected!=0&&connected!=1)||
       !cc2_json_num(canvas,"active_cid",&active)||active<-1||active>3||active!=(int)active){
        yyjson_doc_free(doc);return 0;
    }
    out->active_channel=(int)active;
    out->disconnected=connected==0;
    yyjson_val *ps=cc2_json_obj(status,"print_stats");
    const char *state=ps?cc2_json_str(ps,"state"):NULL;
    int idle=state&&(!strcmp(state,"standby")||!strcmp(state,"complete")||!strcmp(state,"cancelled"));
    out->native_idle=idle;
    out->idle=out->disconnected&&active==-1&&idle;
    yyjson_val *sensor=cc2_json_obj(status,"filament_switch_sensor filament_sensor");
    if(sensor&&yyjson_obj_get(sensor,"filament_detected")){
        int det=0;
        if(cc2_json_bool(sensor,"filament_detected",&det)){out->have_sensor=1;out->filament_detected=det;}
    }
    yyjson_val *external=cc2_json_obj(lite,"extern_channel");
    yyjson_val *fil=external?cc2_json_obj(external,"filament"):NULL;
    if(fil){
        size_t flen=0;
        char *written=yyjson_val_write(fil,YYJSON_WRITE_NOFLAG,&flen);
        if(written&&flen<sizeof(out->filament_buf)){
            memcpy(out->filament_buf,written,flen+1);
            out->filament=out->filament_buf;
            out->filament_end=out->filament_buf+flen;
        }
        free(written);
        const char *temp=cc2_json_str(fil,"nozzle_max_temp");
        if(temp&&*temp){
            char *tail=NULL;double v=strtod(temp,&tail);
            if(tail>temp&&*tail=='\0'&&isfinite(v)&&v>=120&&v<=CC2_NOZZLE_TARGET_MAX)out->temperature=v;
        }
    }
    yyjson_doc_free(doc);
    return 1;
}
#endif
