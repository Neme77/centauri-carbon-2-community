/* SPDX-License-Identifier: GPL-3.0-or-later
 * The screen controls Auto only. No manual heating, lease acquisition,
 * fault reset, mode change on Panda, or change to a drying cycle. */
#ifndef CC2_BREATH_STATE_H
#define CC2_BREATH_STATE_H
#include "cc2_json.h"
#include <ctype.h>
#include <stdio.h>
#include <stdint.h>
typedef struct { char type, ip[16], token[65]; } breath_config;
typedef struct {
    int current, target, max, on, editable, threshold;
    unsigned revision;
    char device[64], boot[65];
} breath_state;

static int breath_ip(const char *ip) {
    unsigned v[4]={0};
    for(int i=0;i<4;i++){
        const char *b=ip;
        while(*ip>='0'&&*ip<='9'){
            if(ip-b>=3)return 0;
            v[i]=v[i]*10u+(unsigned)(*ip++-'0');
        }
        if(ip==b || v[i]>255 || (ip-b>1 && *b=='0'))return 0;
        if(i<3 && *ip++!='.')return 0;
    }
    return !*ip && v[3]!=0 && v[3]!=255 && (v[0]==10 || (v[0]==192&&v[1]==168) ||
        (v[0]==172&&v[1]>=16&&v[1]<=31));
}
/* One canonical, length-bounded record. No URL, port, path or DNS. */
static int breath_decode(const char *s, size_t n, breath_config *out) {
    memset(out,0,sizeof(*out));
    if(n==3 && !memcmp(s,"off",3))return 1;
    if(n<4 || n>82 || (s[0]!='P' && s[0]!='D') || s[1]!=':' || memchr(s,0,n))return 0;
    const char *end=s+n,*p=memchr(s+2,':',n-2);
    if(!p || p-s-2>15 || end-p-1>64 || (*s=='P' && p+1!=end))return 0;
    for(const char *k=p+1;k<end;k++)if(*k<'!' || *k>'~')return 0;
    memcpy(out->ip,s+2,(size_t)(p-s-2));
    if(!breath_ip(out->ip))return 0;
    memcpy(out->token,p+1,(size_t)(end-p-1));
    out->type=*s;
    return 1;
}
typedef struct { yyjson_doc *doc; yyjson_val *val; } breath_json;
static void breath_json_free(breath_json *o){
    if(o && o->doc){yyjson_doc_free(o->doc);o->doc=NULL;o->val=NULL;}
}
static breath_json breath_sub(breath_json o,const char *key){
    return (breath_json){NULL, o.val?cc2_json_obj(o.val,key):NULL};
}
static int breath_word(breath_json o,const char *key,const char *value){
    if(!o.val)return 0;
    yyjson_val *v=yyjson_obj_get(o.val,key);
    if(!v)return 0;
    if(!strcmp(value,"true"))return yyjson_is_true(v);
    if(!strcmp(value,"false"))return yyjson_is_false(v);
    size_t n=strlen(value);
    if(n>=2 && value[0]=='"' && value[n-1]=='"'){
        const char *s=cc2_json_val_str(v);
        return s && strlen(s)==n-2 && !memcmp(s,value+1,n-2);
    }
    int num=0;
    if(cc2_json_val_int(v,&num)){
        char buf[32];snprintf(buf,sizeof(buf),"%d",num);
        return !strcmp(buf,value);
    }
    return 0;
}
static int breath_id(breath_json o,const char *key,char *dst,size_t cap){
    const char *s=o.val?cc2_json_str(o.val,key):NULL;
    if(!s)return 0;
    size_t i=0;
    for(;s[i];i++){
        if(i+1>=cap || !(isalnum((unsigned char)s[i])||s[i]=='-'||s[i]=='_'))return 0;
        dst[i]=s[i];
    }
    dst[i]=0;
    return i>0;
}
static int breath_number(breath_json o,const char *key,int low,int high,int *out){
    double d;
    if(!o.val||!cc2_json_num(o.val,key,&d)||d<low||d>high)return 0;
    *out=(int)d;
    return d==*out;
}
static int breath_state_read(breath_json root, char type, breath_state *s){
    memset(s,0,sizeof(*s));
    s->max=60;
    double current;
    if(type=='P'){
        breath_json p=breath_sub(root,"settings");
        int mode;
        if(!p.val || !cc2_json_num(p.val,"warehouse_temper",&current) ||
           !breath_number(p,"work_mode",1,3,&mode) ||
           !breath_number(p,"set_temp",0,100,&s->target))return 0;
        if(breath_word(p,"work_on","true"))s->on=1;
        else if(!breath_word(p,"work_on","false") && !breath_number(p,"work_on",0,1,&s->on))return 0;
        s->editable=mode==1 && breath_number(p,"hotbedtemp",1,150,&s->threshold);
    }else if(type=='D'){
        breath_json params=breath_sub(root,"params"), target=breath_sub(root,"target");
        breath_json sensors=breath_sub(root,"sensors"), chamber=breath_sub(sensors,"chamber");
        breath_json safety=breath_sub(root,"safety");
        int max,revision;
        if(!breath_word(root,"api_version","2") ||
           !breath_id(root,"device_id",s->device,sizeof(s->device)) ||
           !breath_id(root,"boot_id",s->boot,sizeof(s->boot)) ||
           !breath_number(root,"state_revision",0,2147483647,&revision) ||
           !breath_word(chamber,"status","\"ok\"") ||
           !chamber.val || !cc2_json_num(chamber.val,"temperature_c",&current) ||
           !breath_number(params,"auto_target_c",0,100,&s->target) ||
           !breath_number(target,"maximum_c",1,100,&max))return 0;
        s->revision=(unsigned)revision;
        if(max<s->max)s->max=max;
        s->on=breath_word(root,"mode","\"auto\"");
        s->editable=(s->on||breath_word(root,"mode","\"off\"")) &&
            breath_word(safety,"fault_latched","false") && breath_word(safety,"inhibited","false") &&
            breath_word(breath_sub(sensors,"ptc"),"status","\"ok\"") &&
            breath_word(breath_sub(root,"drying"),"active","false") &&
            breath_word(breath_sub(breath_sub(root,"control"),"lease"),"active","false") &&
            breath_number(params,"auto_bed_threshold_c",1,150,&s->threshold);
    }else return 0;
    if(current<0 || current>99)return 0;
    s->current=(int)(current+0.5);
    s->editable=s->editable && s->target>=40 && s->target<=s->max;
    return 1;
}
/* Strict RFC 8259 + duplicate-key rejection before extracting accessory fields. */
static int breath_document(const char *s,breath_json *o){
    *o=(breath_json){NULL,NULL};
    yyjson_doc *doc=cc2_json_parse(s,strlen(s));
    yyjson_val *root=doc?yyjson_doc_get_root(doc):NULL;
    if(!root||!yyjson_is_obj(root)||!cc2_json_no_dup_keys(root)){
        yyjson_doc_free(doc);
        return 0;
    }
    *o=(breath_json){doc,root};
    return 1;
}
static int breath_change_ok(const breath_state *seen,const breath_state *now,int change){
    return seen->editable && now->editable && seen->target==now->target &&
        seen->threshold==now->threshold && seen->on==now->on && seen->max==now->max &&
        seen->revision==now->revision && !strcmp(seen->device,now->device) &&
        !strcmp(seen->boot,now->boot) &&
        (change==0?now->on:(change>=40 && change<=now->max));
}
#endif
