#ifndef CC2_LOAD_CELL_GUIDE_CORE_H
#define CC2_LOAD_CELL_GUIDE_CORE_H
#include "cc2_json.h"
#include <ctype.h>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {CELL_OFF,CELL_ZERO,CELL_LOAD,CELL_REVIEW,CELL_APPLIED,CELL_SAVED,CELL_UNKNOWN};
enum {CELL_TARE=1,CELL_START,CELL_ZERO_ACTION,CELL_MEASURE,CELL_ACCEPT,CELL_ABORT,CELL_SAVE,CELL_RESTART,CELL_DISCARD};
typedef struct {
    int understood,registered,foreign,pending,other_pending,have_parameters;
    double counts_per_gram,tare_counts,safety_limit,configured_counts,configured_tare;
} cell_snapshot;
typedef struct {int tare,measurement,accept_prompt,accepted,aborted;double percent,counts,counts_per_gram,capacity;} cell_report;

static inline int cell_number(yyjson_val *obj,const char *key,double *value){
    yyjson_val *v=yyjson_obj_get(obj,key);if(!v)return 0;
    if(yyjson_is_str(v)){
        const char *s=cc2_json_val_str(v);if(!s||!*s)return 0;
        char *tail;errno=0;double d=strtod(s,&tail);
        if(errno||tail==s||*tail||!isfinite(d))return 0;
        *value=d;return 1;
    }
    return cc2_json_val_num(v,value);
}
static inline int cell_string_is(yyjson_val *obj,const char *key,const char *expected){
    const char *s=cc2_json_str(obj,key);
    return s&&!strcmp(s,expected);
}
/* The registry check prevents generic TARE/ACCEPT/ABORT commands from being
 * sent to a probe calibration or another native interactive tool. */
static inline cell_snapshot cell_parse_snapshot(const char *json,size_t length){
    cell_snapshot s={0};
    char pool[16384];
    yyjson_doc *doc=cc2_json_parse_pool(json,length,pool,sizeof(pool));
    if(!doc)doc=cc2_json_parse(json,length);
    yyjson_val *root=doc?yyjson_doc_get_root(doc):NULL;
    if(!root||!yyjson_is_obj(root)||yyjson_obj_get(root,"error")){yyjson_doc_free(doc);return s;}
    yyjson_val *result=cc2_json_obj(root,"result");
    yyjson_val *status=result?cc2_json_obj(result,"status"):NULL;
    yyjson_val *gcode=status?cc2_json_obj(status,"gcode"):NULL;
    yyjson_val *commands=gcode?cc2_json_obj(gcode,"commands"):NULL;
    yyjson_val *config=status?cc2_json_obj(status,"configfile"):NULL;
    int pending=0;
    if(!commands||!config||!cc2_json_bool(config,"save_config_pending",&pending)){yyjson_doc_free(doc);return s;}
    s.pending=pending;
    const char *names[]={"ABORT","ACCEPT","TARE","CALIBRATE"};
    const char *help[]={"Abort load cell calibration tool","Accept calibration results and apply to load cell","Tare the load cell","Enter the load cell value in grams"};
    int present=0,matching=0;
    for(int i=0;i<4;i++){
        yyjson_val *entry=yyjson_obj_get(commands,names[i]);
        if(!entry)continue;
        present++;
        if(yyjson_is_obj(entry)&&cell_string_is(entry,"help",help[i]))matching++;
    }
    s.registered=present==4&&matching==4;s.foreign=present&&!s.registered;
    yyjson_val *items_raw=yyjson_obj_get(config,"save_config_pending_items");
    if(!items_raw||!yyjson_is_obj(items_raw)){
        if(s.pending||!items_raw||!yyjson_is_null(items_raw)){yyjson_doc_free(doc);return s;}
    }else if(yyjson_obj_size(items_raw)>0){
        yyjson_val *section=cc2_json_obj(items_raw,"load_cell_probe");
        if(!section){s.other_pending=1;}
        else{
            /* Exactly this section and its two native calibration keys may be saved. */
            size_t idx,max;yyjson_val *k,*v;int sections=0;
            yyjson_obj_foreach(items_raw,idx,max,k,v){
                if(!yyjson_is_obj(v)){yyjson_doc_free(doc);return s;}
                if(strcmp(yyjson_get_str(k),"load_cell_probe"))s.other_pending=1;
                sections++;
            }
            int keys=0;
            yyjson_obj_foreach(section,idx,max,k,v){
                const char *ks=yyjson_get_str(k);
                if(strcmp(ks,"counts_per_gram")&&strcmp(ks,"reference_tare_counts"))s.other_pending=1;
                keys++;
            }
            s.have_parameters=sections==1&&keys==2&&cell_number(section,"counts_per_gram",&s.counts_per_gram)&&
                cell_number(section,"reference_tare_counts",&s.tare_counts)&&s.counts_per_gram>=1&&s.counts_per_gram<=1e9&&
                s.tare_counts>=INT32_MIN&&s.tare_counts<=INT32_MAX;
            if(!s.have_parameters)s.other_pending=1;
        }
        if(!s.pending)s.other_pending=1;
    }else if(s.pending)s.other_pending=1;
    yyjson_val *settings=cc2_json_obj(config,"settings");
    yyjson_val *load=settings?cc2_json_obj(settings,"load_cell_probe"):NULL;
    if(load){
        if(!cell_number(load,"safety_limit",&s.safety_limit)||!cell_number(load,"counts_per_gram",&s.configured_counts)||
           !cell_number(load,"reference_tare_counts",&s.configured_tare)){yyjson_doc_free(doc);return s;}
    }
    yyjson_doc_free(doc);
    s.understood=1;return s;
}
static inline double cell_max_grams(double safety_limit){return isfinite(safety_limit)&&safety_limit>=50?fmin(1000,safety_limit):0;}
static inline int cell_grams_valid(double grams,double safety_limit){return isfinite(grams)&&grams>=50&&grams<=cell_max_grams(safety_limit);}
static inline int cell_step_allowed(int state,int action,int owned,int fresh_idle,int cold){
    if(!fresh_idle)return 0;
    if(action==CELL_ABORT)return owned&&(state==CELL_ZERO||state==CELL_LOAD||state==CELL_REVIEW||state==CELL_UNKNOWN);
    if(!cold)return 0;
    switch(action){
      case CELL_TARE:case CELL_START:return state==CELL_OFF;
      case CELL_ZERO_ACTION:return owned&&(state==CELL_ZERO||state==CELL_LOAD||state==CELL_REVIEW);
      case CELL_MEASURE:return owned&&(state==CELL_LOAD||state==CELL_REVIEW);
      case CELL_ACCEPT:return owned&&state==CELL_REVIEW;
      case CELL_SAVE:return owned&&state==CELL_APPLIED;
      case CELL_RESTART:return owned&&state==CELL_SAVED;
      case CELL_DISCARD:return owned&&(state==CELL_APPLIED||state==CELL_UNKNOWN);
      default:return 0;
    }
}
/* Recognise the native English protocol reports, while the UI translates its
 * own instructions. Unknown output stays visible but cannot advance a step. */
static inline cell_report cell_parse_reports(const char *reports,size_t length){
    cell_report result={0};
    if(!reports||!length)return result;
    char *wrapped=malloc(length+3);
    if(!wrapped)return result;
    wrapped[0]='[';memcpy(wrapped+1,reports,length);wrapped[length+1]=']';wrapped[length+2]=0;
    yyjson_doc *doc=cc2_json_parse(wrapped,length+2);
    free(wrapped);
    yyjson_val *arr=doc?yyjson_doc_get_root(doc):NULL;
    if(!arr||!yyjson_is_arr(arr)){yyjson_doc_free(doc);return result;}
    size_t idx,max;yyjson_val *item;
    yyjson_arr_foreach(arr,idx,max,item){
        const char *s=cc2_json_val_str(item);
        if(!s){yyjson_doc_free(doc);return (cell_report){0};}
        char text[1024];size_t used=0;
        for(const unsigned char *q=(const unsigned char *)s;*q;q++){
            unsigned char c=*q;
            if(c=='\n'||c=='\r'||c=='\t')c=' ';
            if(used+1>=sizeof(text)){yyjson_doc_free(doc);return (cell_report){0};}
            text[used++]=(char)c;
        }
        text[used]=0;const char *message=!strncmp(text,"// ",3)?text+3:text;
        double percent=0,counts_per_gram=0,capacity=0;long long counts=0;int n=0;
        if(sscanf(message,"Load cell tare value: %lf%% (%lld)%n",&percent,&counts,&n)==2&&n&&message[n]==0){
            if(result.tare||!isfinite(percent)||fabs(percent)>100||counts<INT32_MIN||counts>INT32_MAX){yyjson_doc_free(doc);return (cell_report){0};}
            result.tare=1;result.percent=percent;result.counts=(double)counts;
        }else if(sscanf(message,"Calibration value: %lf%% (%lld), Counts/gram: %lf, Total capacity: +/- %lfKg%n",&percent,&counts,&counts_per_gram,&capacity,&n)==4&&n&&message[n]==0){
            if(result.measurement||!isfinite(percent)||fabs(percent)>100||counts<INT32_MIN||counts>INT32_MAX||
               !isfinite(counts_per_gram)||counts_per_gram<1||counts_per_gram>1e9||!isfinite(capacity)||capacity<=0){yyjson_doc_free(doc);return (cell_report){0};}
            result.measurement=1;result.percent=percent;result.counts=(double)counts;result.counts_per_gram=counts_per_gram;result.capacity=capacity;
        }else if(!strcmp(message,"Accept calibration with the ACCEPT command."))result.accept_prompt=1;
        else if(!strcmp(message,"Load cell calibration aborted"))result.aborted=1;
        else if(sscanf(message,"Load cell calibration settings: counts_per_gram: %lf reference_tare_counts: %lld%n",&counts_per_gram,&counts,&n)==2&&n&&message[n]==0){
            if(result.accepted||!isfinite(counts_per_gram)||counts_per_gram<1||counts_per_gram>1e9||counts<INT32_MIN||counts>INT32_MAX){yyjson_doc_free(doc);return (cell_report){0};}
            result.accepted=1;result.counts_per_gram=counts_per_gram;result.counts=(double)counts;
        }
    }
    yyjson_doc_free(doc);
    return result;
}
#endif
