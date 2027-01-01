/* Application backup format v1. Validation without file writes, global-store changes or printer RPCs. */
#include "thermal_limits.h"
#define BK_MAX (512U * 1024U)
#define BK_PREFS 1U
#define BK_MATERIALS 2U
#define BK_PLATES 4U
#define BK_SPOOLS 8U

typedef struct {
    unsigned sections;
    char version[32];
    long long created;
    char preferences[512], custom_buttons[CUSTOM_JSON_MAX+1], materials[8193];
    plate_store plate_data;
    spool_store spool_data;
} backup_data;

static uint32_t bk_crc(const char *data, size_t length) {
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < length; i++) {
        crc ^= (unsigned char)data[i];
        for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1U)));
    }
    return ~crc;
}

/* Strict JSON validation via yyjson: rejects duplicates, nonfinite numbers,
 * malformed/trailing data, excessive recursion (>20) or node counts (>50000),
 * and non-[A-Za-z0-9_] object keys (>64 chars or >40 keys per object). */
static int bk_check_tree(yyjson_val *v, unsigned depth, unsigned *nodes) {
    if (!v || depth > 20 || ++*nodes > 50000) return 0;
    if (yyjson_is_obj(v)) {
        if (yyjson_obj_size(v) > 40) return 0;
        size_t idx, max; yyjson_val *k, *val;
        yyjson_obj_foreach(v, idx, max, k, val) {
            const char *ks = yyjson_get_str(k);
            size_t kl = yyjson_get_len(k);
            if (!ks || kl > 64) return 0;
            for (size_t i = 0; i < kl; ++i) {
                unsigned char ch = (unsigned char)ks[i];
                if (!isalnum(ch) && ch != '_') return 0;
            }
            size_t j = 0; yyjson_val *k2, *v2;
            yyjson_obj_foreach(v, j, max, k2, v2) {
                (void)v2;
                if (j >= idx) break;
                if (yyjson_get_len(k2) == kl && memcmp(yyjson_get_str(k2), ks, kl) == 0) return 0;
            }
            if (!bk_check_tree(val, depth + 1, nodes)) return 0;
        }
    } else if (yyjson_is_arr(v)) {
        size_t idx, max; yyjson_val *item;
        yyjson_arr_foreach(v, idx, max, item) {
            if (!bk_check_tree(item, depth + 1, nodes)) return 0;
        }
    } else if (yyjson_is_str(v)) {
        if (!cc2_json_val_str(v)) return 0;
    } else if (yyjson_is_real(v)) {
        if (!isfinite(yyjson_get_real(v))) return 0;
    }
    return 1;
}

static yyjson_doc *bk_json_doc(const char *text, size_t length) {
    if (!text || !length || length > BK_MAX) return NULL;
    yyjson_doc *doc = cc2_json_parse(text, length);
    if (!doc) return NULL;
    unsigned nodes = 0;
    if (!bk_check_tree(yyjson_doc_get_root(doc), 0, &nodes)) {
        yyjson_doc_free(doc);
        return NULL;
    }
    return doc;
}

static int bk_keys(yyjson_val *o, const char *allowed) {
    if (!o || !yyjson_is_obj(o)) return 0;
    size_t idx, max; yyjson_val *k, *v;
    yyjson_obj_foreach(o, idx, max, k, v) {
        (void)v;
        char key[70];
        int n = snprintf(key, sizeof(key), ",%s,", yyjson_get_str(k));
        if (n < 0 || n >= (int)sizeof(key) || !strstr(allowed, key)) return 0;
    }
    return 1;
}

static int bk_int(yyjson_val *o, const char *key, int min, int max, int *out) {
    int value = 0;
    if (!cc2_json_int(o, key, &value) || value < min || value > max) return 0;
    if (out) *out = value;
    return 1;
}

static int bk_text(yyjson_val *o, const char *key, char *out, size_t cap) {
    const char *s = cc2_json_str(o, key);
    if (!s) return 0;
    size_t n = strlen(s);
    if (n >= cap || memchr(s, '\\', n)) return 0;
    memcpy(out, s, n + 1);
    return 1;
}

typedef int (*bk_item_fn)(yyjson_val *, void *);
static int bk_list(yyjson_val *o, const char *key, bk_item_fn fn, void *ctx, int max) {
    yyjson_val *list = cc2_json_arr(o, key);
    if (!list) return 0;
    int count = 0;
    size_t idx, arr_max; yyjson_val *item;
    yyjson_arr_foreach(list, idx, arr_max, item) {
        if (!yyjson_is_obj(item) || count++ >= max || !fn(item, ctx)) return 0;
    }
    return count;
}

/* Distinguish an empty valid list from validation failure. */
static int bk_array(yyjson_val *o, const char *key, bk_item_fn fn, void *ctx, int max) {
    yyjson_val *list = cc2_json_arr(o, key);
    if (!list) return 0;
    return yyjson_arr_size(list) == 0 || bk_list(o, key, fn, ctx, max) > 0;
}

static int bk_plate_taken(const plate_store *s, const char *id) {
    for (int i = 0; i < s->count; i++) if (!strcmp(s->plates[i].id, id)) return 1;
    for (int i = 0; i < s->measure_count; i++) if (!strcmp(s->measures[i].id, id)) return 1;
    for (int i = 0; i < s->nozzle_count; i++) if (!strcmp(s->nozzles[i].id, id)) return 1;
    return 0;
}
static int bk_mesh(yyjson_val *mesh) {
    return mesh && bk_keys(mesh, ",x_count,y_count,min_x,max_x,min_y,max_y,mesh_x_pps,mesh_y_pps,algo,tension,offset,points,") &&
        bk_int(mesh, "x_count", 3, PLATE_GRID_MAX, NULL) && bk_int(mesh, "y_count", 3, PLATE_GRID_MAX, NULL) &&
        bk_int(mesh, "mesh_x_pps", 0, 10, NULL) && bk_int(mesh, "mesh_y_pps", 0, 10, NULL);
}
typedef struct { plate_store *store;
    int kind;
} bk_plate_context;
static int bk_plate_item(yyjson_val *o, void *opaque) {
    bk_plate_context *ctx = opaque;
    plate_store *s = ctx->store;
    if (ctx->kind == 0) {
        if (s->nozzle_count >= PLATE_NOZZLES_MAX || !bk_keys(o,",id,name,diameter,z_offset,")) return 0;
        plate_nozzle *n = &s->nozzles[s->nozzle_count];
        if (!plates_parse_nozzle(o,n) || bk_plate_taken(s,n->id)) return 0;
        for (int i=0;i<s->nozzle_count;i++) if (!strcmp(s->nozzles[i].name,n->name)) return 0;
        s->nozzle_count++;
        return 1;
    }
    if (ctx->kind == 1 || ctx->kind == 2) {
        if (s->count >= PLATES_MAX || !bk_keys(o,",id,name,side,z_offset,measure,")) return 0;
        plate_entry *p = &s->plates[s->count];
        plate_measure unused;
        if (!plates_parse_plate(o,ctx->kind==2?3:2,p,&unused) || bk_plate_taken(s,p->id) ||
            (ctx->kind==2 && p->measure[0])) return 0;
        for (int i=0;i<s->count;i++) if (!strcmp(s->plates[i].name,p->name)) return 0;
        s->count++;
        return 1;
    }
    if (s->measure_count >= PLATE_MEASURES_MAX || !bk_keys(o,",id,plate,temp,nozzle,measured,mesh,prior,")) return 0;
    long long measured;
    if (!plates_member_time(o,"measured",&measured) || measured < 0 ||
        !bk_int(o,"temp",PLATE_TEMP_MIN,PLATE_TEMP_MAX,NULL)) return 0;
    yyjson_val *mesh=cc2_json_obj(o,"mesh");
    if (!bk_mesh(mesh)) return 0;
    yyjson_val *prior_raw=yyjson_obj_get(o,"prior");
    if (prior_raw) {
        yyjson_val *pm; long long when;
        if (!yyjson_is_obj(prior_raw) || !bk_keys(prior_raw,",measured,mesh,") ||
            !plates_member_time(prior_raw,"measured",&when) || when < 0 ||
            !(pm=cc2_json_obj(prior_raw,"mesh")) || !bk_mesh(pm)) return 0;
    }
    plate_measure *m=&s->measures[s->measure_count];
    if (!plates_parse_measure(o,m) || bk_plate_taken(s,m->id)) return 0;
    s->measure_count++;
    return 1;
}

static int bk_plates(yyjson_val *o,plate_store *s) {
    memset(s,0,sizeof(*s));
    if (!bk_keys(o,",version,current,pending,nozzle,nozzles,plates,uncalibrated,measures,match_temperature,") ||
        !bk_int(o,"version",2,2,NULL) || !plates_parse_id(o,"current",s->current) ||
        !plates_parse_id(o,"pending",s->pending) || !plates_parse_id(o,"nozzle",s->nozzle)) return 0;
    bk_plate_context ctx={s,0};
    if (!bk_array(o,"nozzles",bk_plate_item,&ctx,PLATE_NOZZLES_MAX)) return 0;
    ctx.kind=1;
    if (!bk_array(o,"plates",bk_plate_item,&ctx,PLATES_MAX)) return 0;
    ctx.kind=2;
    if (!bk_array(o,"uncalibrated",bk_plate_item,&ctx,PLATES_MAX)) return 0;
    ctx.kind=3;
    if (!bk_array(o,"measures",bk_plate_item,&ctx,PLATE_MEASURES_MAX)) return 0;
    if(yyjson_obj_get(o,"match_temperature")){
        int m=0;if(!cc2_json_bool(o,"match_temperature",&m))return 0;
        s->match=m;
    }
    for(int i=0;i<s->measure_count;i++) {
        plate_measure *m=&s->measures[i];
        int plate=0,nozzle=!m->nozzle[0];
        for(int j=0;j<s->count;j++)plate|=!strcmp(m->plate,s->plates[j].id);
        for(int j=0;j<s->nozzle_count;j++)nozzle|=!strcmp(m->nozzle,s->nozzles[j].id);
        if(!plate||!nozzle)return 0;
    }
    int current=!s->current[0],pending=!s->pending[0],nozzle=!s->nozzle[0];
    for(int i=0;i<s->count;i++) {
        plate_entry *p=&s->plates[i];
        int found=!p->measure[0], any=0;
        for(int j=0;j<s->measure_count;j++) {
            plate_measure *m=&s->measures[j];
            if(!strcmp(m->plate,p->id)){any=1;
                if(!strcmp(m->id,p->measure))found=1;
            }
        }
        if(!found||(!p->measure[0]&&(any||!strcmp(s->current,p->id)||!strcmp(s->pending,p->id))))return 0;
        current|=!strcmp(s->current,p->id);
        pending|=!strcmp(s->pending,p->id);
    }
    for(int i=0;i<s->nozzle_count;i++)nozzle|=!strcmp(s->nozzle,s->nozzles[i].id);
    return current&&pending&&nozzle;
}

typedef struct { spool_store *store;
    int kind, slot;
} bk_spool_context;
static int bk_spool_item(yyjson_val *o,void *opaque) {
    bk_spool_context *ctx=opaque;
    spool_store *s=ctx->store;
    if(ctx->kind==0) {
        if(s->count>=SPOOLS_MAX || !bk_keys(o,",id,name,brand,material,color,optical,diameter,density,net,remaining,tare,low,price,note,created,used,archived,spoolman_id,spoolman_unsent,spoolman_inflight,spoolman_base,"))return 0;
        spool_entry *p=&s->spools[s->count];
        if(!spools_parse_entry(o,p))return 0;
        /* The sync accounting belongs to the link to one Spoolman server; a restore starts with sync off. */
        p->spoolman_unsent=p->spoolman_inflight=0;
        p->spoolman_base=-1;
        for(int i=0;i<s->count;i++)if(!strcmp(p->id,s->spools[i].id))return 0;
        s->count++;
        return 1;
    }
    if(ctx->kind==1) {
        if(ctx->slot>=SPOOL_SLOTS || !bk_keys(o,",spool,last,question,question_since,question_mm,question_job,question_uuid,seen,") ||
            !bk_int(o,"question",0,2,NULL))return 0;
        yyjson_val *seen=yyjson_obj_get(o,"seen");
        if(seen&&yyjson_is_obj(seen)) {
            if(!bk_keys(seen,",status,type,name,color,brand,code,") || !bk_int(seen,"status",0,2,NULL))return 0;
        }
        return spools_parse_slot(o,&s->slots[ctx->slot++]);
    }
    if(s->log_count>=SPOOL_LOG_MAX || !bk_keys(o,",time,spool,slot,kind,grams,mm,job,job_uuid,result,") ||
        !bk_int(o,"slot",-1,SPOOL_SLOTS-1,NULL))return 0;
    if(!spools_parse_event(o,&s->log[s->log_count]))return 0;
    s->log_count++;
    return 1;
}
static int bk_job_item(yyjson_val *o,void *unused) {
    (void)unused;
    return bk_keys(o,",mm,grams,spool,");
}
static int bk_spools(yyjson_val *o,spool_store *s) {
    memset(s,0,sizeof(*s));
    if(!bk_keys(o,",version,enabled,slots,job,spools,log,spoolman_url,spoolman_basic_auth,spoolman_enabled,") || !bk_int(o,"version",1,1,NULL) ||
        !spools_bool_member(o,"enabled",&s->enabled))return 0;
    yyjson_val *job=cc2_json_obj(o,"job");
    if(!job || !bk_keys(job,",active,baseline,last_tray,file,uuid,used,duration,between,started,result,slots,") ||
        !bk_int(job,"last_tray",-1,3,NULL) ||
        bk_list(job,"slots",bk_job_item,NULL,SPOOL_SLOTS)!=SPOOL_SLOTS || !spools_parse_job(job,&s->job))return 0;
    bk_spool_context ctx={s,0,0};
    if(!bk_array(o,"spools",bk_spool_item,&ctx,SPOOLS_MAX))return 0;
    ctx.kind=1;
    if(bk_list(o,"slots",bk_spool_item,&ctx,SPOOL_SLOTS)!=SPOOL_SLOTS)return 0;
    ctx.kind=2;
    if(!bk_array(o,"log",bk_spool_item,&ctx,SPOOL_LOG_MAX))return 0;
    for(int i=0;i<SPOOL_SLOTS;i++) {
        const char *id=s->slots[i].spool;
        int found=!*id;
        for(int j=0;j<s->count;j++)found|=!strcmp(id,s->spools[j].id);
        if(!found)return 0;
        for(int j=0;j<i;j++)if(*id&&!strcmp(id,s->slots[j].spool))return 0;
        if(s->job.active&&s->job.spool[i][0]) {
            found=0;
            for(int j=0;j<s->count;j++)found|=!strcmp(s->job.spool[i],s->spools[j].id);
            if(!found)return 0;
        }
    }
    return 1;
}

static int bk_preferences(yyjson_val *o,char out[512],char custom[CUSTOM_JSON_MAX+1]) {
    if(!bk_keys(o,",language,theme,quick1,quick2,quick3,quick4,camera_persistent,adaptive_leveling,printer_name,custom_buttons,"))return 0;
    custom[0]=0;
    yyjson_val *cb=yyjson_obj_get(o,"custom_buttons");
    if(cb) {
        if(!custom_buttons_valid(cb))return 0;
        size_t len=0;
        char *written=yyjson_val_write(cb,YYJSON_WRITE_NOFLAG,&len);
        if(!written||len>CUSTOM_JSON_MAX){free(written);return 0;}
        memcpy(custom,written,len+1);
        free(written);
    }
    char lang[9],theme_code[25],quick[4][32],name[PRINTER_NAME_MAX+1]="",name_member[PRINTER_NAME_MAX+24]="";
    /* Optional, and written back only when it is not the default, so a backup without a name still restores on older versions. */
    if(yyjson_obj_get(o,"printer_name")&&(!bk_text(o,"printer_name",name,sizeof(name))||!printer_name_valid(name,strlen(name))))return 0;
    if(name[0]&&strcmp(name,PRINTER_NAME_DEFAULT))snprintf(name_member,sizeof(name_member),",\"printer_name\":\"%s\"",name);
    int camera,adaptive=0;
    if(!bk_text(o,"language",lang,sizeof(lang)) ||
        (*lang&&(strlen(lang)!=2||!isalpha((unsigned char)lang[0])||!isalpha((unsigned char)lang[1])||
         !strstr(",en,it,fr,es,hu,cs,pl,ru,zh,de,",lang))) || !bk_text(o,"theme",theme_code,sizeof(theme_code)) ||
        !theme_valid(theme_code,strlen(theme_code)) || !spools_bool_member(o,"camera_persistent",&camera) ||
        (yyjson_obj_get(o,"adaptive_leveling")&&!spools_bool_member(o,"adaptive_leveling",&adaptive)))return 0;
    for(int i=0;i<4;i++) {
        char key[]="quick1";
        key[5]=(char)('1'+i);
        if(!bk_text(o,key,quick[i],sizeof(quick[i])) || !quick_action_valid(quick[i]))return 0;
    }
    snprintf(out,512,"{\"language\":\"%s\",\"theme\":\"%s\",\"quick1\":\"%s\",\"quick2\":\"%s\",\"quick3\":\"%s\",\"quick4\":\"%s\",\"camera_persistent\":%s%s%s}\n",
        lang,theme_code,quick[0],quick[1],quick[2],quick[3],camera?"true":"false",
        adaptive?",\"adaptive_leveling\":true":"",name_member);
    return 1;
}

typedef struct { char names[256][17];
    int count;
} bk_material_context;
static int bk_material_item(yyjson_val *o,void *opaque) {
    bk_material_context *ctx=opaque;
    int nz,bed,min,max;
    if(ctx->count>=256 || !bk_keys(o,",name,nozzle,bed,min,max,") ||
        !bk_text(o,"name",ctx->names[ctx->count],17))return 0;
    const char *name=ctx->names[ctx->count];
    size_t n=strlen(name);
    if(!n||name[0]==' '||name[n-1]==' '||strspn(name,"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 +_-")!=n)return 0;
    for(int i=0;i<ctx->count;i++)if(!strcmp(name,ctx->names[i]))return 0;
    if(!bk_int(o,"nozzle",0,CC2_NOZZLE_TARGET_MAX,&nz)||!bk_int(o,"bed",0,120,&bed)||
       !bk_int(o,"min",0,350,&min)||!bk_int(o,"max",0,350,&max)||min>max)return 0;
    ctx->count++;
    return 1;
}
static int bk_materials(yyjson_val *arr,char out[8193]) {
    if(!arr||!yyjson_is_arr(arr)||yyjson_arr_size(arr)==0||yyjson_arr_size(arr)>256)return 0;
    bk_material_context ctx={{{0}},0};
    size_t idx,max;yyjson_val *item;
    yyjson_arr_foreach(arr,idx,max,item) {
        if(!yyjson_is_obj(item)||!bk_material_item(item,&ctx))return 0;
    }
    size_t len=0;
    char *written=yyjson_val_write(arr,YYJSON_WRITE_NOFLAG,&len);
    if(!written||len>8192){free(written);return 0;}
    memcpy(out,written,len+1);
    free(written);
    return 1;
}

/* Manual JSON scan (runs only alongside bk_json_doc() validation):
 * Existing exported backups store a CRC-32 computed over the exact raw bytes of
 * top-level `"data":{...}`. Re-serializing through yyjson would alter whitespace
 * or key formatting and break checksum verification on existing backups. Safe
 * because bk_json_doc() strictly validates the document first (including
 * [A-Za-z0-9_] keys and duplicate-key rejection). */
static int bk_data_span(const char *text,size_t length,const char **start_out,const char **end_out) {
    const char *p=text,*end=text+length;
    while(p<end&&isspace((unsigned char)*p))p++;
    if(p>=end||*p++!='{')return 0;
    int depth=1;
    while(p<end&&depth>0) {
        if(*p=='"') {
            const char *ks=p++;
            while(p<end){if(*p=='\\'){p+=2;continue;}if(*p=='"'){p++;break;}p++;}
            if(depth==1&&p-ks==6&&!memcmp(ks,"\"data\"",6)) {
                while(p<end&&isspace((unsigned char)*p))p++;
                if(p<end&&*p==':') {
                    p++;
                    while(p<end&&isspace((unsigned char)*p))p++;
                    if(p<end&&*p=='{') {
                        const char *ds=p++;int d=1;
                        while(p<end&&d>0){
                            if(*p=='"'){p++;while(p<end){if(*p=='\\'){p+=2;continue;}if(*p=='"'){p++;break;}p++;}continue;}
                            if(*p=='{'||*p=='[')d++;
                            else if(*p=='}'||*p==']')d--;
                            p++;
                        }
                        if(d==0){*start_out=ds;*end_out=p;return 1;}
                        return 0;
                    }
                }
            }
            continue;
        }
        if(*p=='{'||*p=='[')depth++;
        else if(*p=='}'||*p==']')depth--;
        p++;
    }
    return 0;
}

static int bk_parse(const char *text,size_t length,backup_data *out) {
    memset(out,0,sizeof(*out));
    yyjson_doc *doc=bk_json_doc(text,length);
    yyjson_val *root=doc?yyjson_doc_get_root(doc):NULL;
    if(!root||!yyjson_is_obj(root)){yyjson_doc_free(doc);return 0;}
    char format[32],checksum[9],model[16],firmware[16];
    yyjson_val *data=cc2_json_obj(root,"data");
    const char *ds=NULL,*de=NULL;
    if(!bk_keys(root,",format,schema,crc32,data,") || !bk_text(root,"format",format,sizeof(format)) ||
       strcmp(format,"cc2-control-backup") || !bk_int(root,"schema",1,1,NULL) ||
       !bk_text(root,"crc32",checksum,sizeof(checksum)) || strlen(checksum)!=8 ||
       strspn(checksum,"0123456789abcdef")!=8 || !data || !bk_data_span(text,length,&ds,&de)){
        yyjson_doc_free(doc);return 0;
    }
    char actual[9];
    snprintf(actual,sizeof(actual),"%08x",bk_crc(ds,(size_t)(de-ds)));
    if(strcmp(checksum,actual) || !bk_keys(data,",model,firmware,version,created,sections,") ||
       !bk_text(data,"model",model,sizeof(model)) || strcmp(model,"CC2") ||
       /* The firmware label is provenance; schema and typed sections determine
        * application-data compatibility. No native firmware is restored. */
       !bk_text(data,"firmware",firmware,sizeof(firmware)) || !*firmware ||
       strspn(firmware,"0123456789.-abcdefghijklmnopqrstuvwxyz")!=strlen(firmware) ||
       !bk_text(data,"version",out->version,sizeof(out->version)) ||
       !*out->version || strspn(out->version,"0123456789.-abcdefghijklmnopqrstuvwxyz")!=strlen(out->version) ||
       !spools_time_member(data,"created",&out->created)){yyjson_doc_free(doc);return 0;}
    yyjson_val *sections=cc2_json_obj(data,"sections");
    if(!sections || !bk_keys(sections,",preferences,materials,plates,spools,")){yyjson_doc_free(doc);return 0;}
    static const char *names[]={"preferences","materials","plates","spools"};
    for(int i=0;i<4;i++) {
        yyjson_val *value=yyjson_obj_get(sections,names[i]);
        if(!value)continue;
        int ok=i==0?bk_preferences(value,out->preferences,out->custom_buttons):i==1?bk_materials(value,out->materials):
            i==2?bk_plates(value,&out->plate_data):bk_spools(value,&out->spool_data);
        if(!ok){yyjson_doc_free(doc);return 0;}
        out->sections|=1U<<i;
    }
    yyjson_doc_free(doc);
    return out->sections!=0;
}

static void bk_inert(backup_data *data) {
    data->plate_data.current[0]=data->plate_data.pending[0]=data->plate_data.nozzle[0]=0;
    spool_store *s=&data->spool_data;
    s->enabled=0;
    memset(&s->job,0,sizeof(s->job));
    s->job.last_tray=-1;
    for(int i=0;i<SPOOL_SLOTS;i++) {
        char previous[17]={0};
        snprintf(previous,sizeof(previous),"%s",s->slots[i].spool[0]?s->slots[i].spool:s->slots[i].last);
        memset(&s->slots[i],0,sizeof(s->slots[i]));
        memcpy(s->slots[i].last,previous,sizeof(previous));
    }
}
