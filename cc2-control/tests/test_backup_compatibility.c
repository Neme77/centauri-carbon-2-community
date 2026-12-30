/* Exercise the complete schema-1 reader on the newer firmware family. */
#ifdef CC2_COMMUNITY_FIRMWARE_VERSION
#undef CC2_COMMUNITY_FIRMWARE_VERSION
#endif
#define CC2_COMMUNITY_FIRMWARE_VERSION "4.5"
#define main cc2_application_main
#include "../src/main.c"
#undef main
#include <assert.h>

static char *fixture(const char *original,const char *model,const char *firmware,const char *version,int schema,size_t *size) {
    yyjson_doc *doc=cc2_json_parse(original,strlen(original));
    assert(doc);
    yyjson_val *data=cc2_json_obj(yyjson_doc_get_root(doc),"data");
    assert(data);
    yyjson_val *sec=cc2_json_obj(data,"sections");
    assert(sec);
    size_t sec_len=0;
    char *sections=yyjson_val_write(sec,0,&sec_len);
    yyjson_doc_free(doc);
    assert(sections);
    char *inner=malloc(BK_MAX),*result=malloc(BK_MAX);
    assert(inner&&result);
    int n=snprintf(inner,BK_MAX,"{\"model\":\"%s\",\"firmware\":\"%s\",\"version\":\"%s\",\"created\":1700000000,\"sections\":%.*s}",
        model,firmware,version,(int)sec_len,sections);
    free(sections);
    assert(n>0&&(unsigned)n<BK_MAX);
    int m=snprintf(result,BK_MAX,"{\"format\":\"cc2-control-backup\",\"schema\":%d,\"crc32\":\"%08x\",\"data\":%s}\n",schema,bk_crc(inner,(size_t)n),inner);
    assert(m>0&&(unsigned)m<BK_MAX);
    free(inner);*size=(size_t)m;return result;
}

static int private_archive(const char *path,int expected) {
    FILE *f=fopen(path,"rb");assert(f);
    char *text=malloc(BK_MAX+1);backup_data *parsed=calloc(1,sizeof(*parsed));assert(text&&parsed);
    size_t n=fread(text,1,BK_MAX+1,f);assert(!ferror(f)&&!fclose(f)&&n<=BK_MAX);
    text[n]=0;
    int accepted=bk_parse(text,n,parsed);
    free(parsed);free(text);
    if(accepted!=expected){fprintf(stderr,"ARCHIVE_EXPECTATION_MISMATCH accepted=%d expected=%d\n",accepted,expected);return 1;}
    printf("ARCHIVE_READER_RESULT=%s\n",accepted?"accepted":"refused");return 0;
}

int main(int argc,char **argv) {
    if(argc==4&&!strcmp(argv[1],"--check-archive"))return private_archive(argv[2],!strcmp(argv[3],"accept"));
    assert(argc==1);
    /* No service main or printer RPC; only missing fixture-file reads and encoding. */
    material_presets_path="./compatibility-fixture-missing-materials.json";
    ui_preferences_path="./compatibility-fixture-missing-preferences.json";
    plates_available=spools_available=1;
    memset(&plates,0,sizeof(plates));memset(&spools,0,sizeof(spools));spools.job.last_tray=-1;
    size_t length;char *exported=bk_export(&length);assert(exported);
    backup_data *parsed=calloc(1,sizeof(*parsed));assert(parsed&&bk_parse(exported,length,parsed)&&parsed->sections==15);
    puts("PASS_COMPAT=current_4_5_export_reimports_unchanged");
    const char *families[]={"4.4","4.4","4.4","4.4.4"};
    const char *versions[]={"1.2.21","1.2.30","1.2.31","1.2.29"};
    for(unsigned i=0;i<4;i++) {
        char *old=fixture(exported,"CC2",families[i],versions[i],1,&length);
        assert(bk_parse(old,length,parsed)&&parsed->sections==15&&!strcmp(parsed->version,versions[i]));
        free(old);printf("PASS_COMPAT=legacy_%s_%s\n",families[i],versions[i]);
    }
    char *bad=fixture(exported,"CC2","4.4","1.2.21",1,&length);
    char *crc=strstr(bad,"\"crc32\":\"");assert(crc);crc[9]=crc[9]=='0'?'1':'0';
    assert(!bk_parse(bad,length,parsed));free(bad);
    puts("PASS_COMPAT=legacy_corrupt_checksum_still_refused");
    bad=fixture(exported,"CC3","4.4","1.2.21",1,&length);assert(!bk_parse(bad,length,parsed));free(bad);
    puts("PASS_COMPAT=foreign_model_still_refused");
    bad=fixture(exported,"CC2","4.6","1.2.33",1,&length);assert(bk_parse(bad,length,parsed));free(bad);
    puts("PASS_COMPAT=supported_schema_is_independent_of_firmware_label");
    bad=fixture(exported,"CC2","4.4","1.2.21",2,&length);assert(!bk_parse(bad,length,parsed));free(bad);
    puts("PASS_COMPAT=unsupported_schema_still_refused");
    bad=fixture(exported,"CC2","","1.2.21",1,&length);assert(!bk_parse(bad,length,parsed));free(bad);
    puts("PASS_COMPAT=missing_firmware_provenance_still_refused");
    assert(!plates.count&&!spools.count&&!backup_pending.preview&&!backup_pending.upload);
    free(parsed);free(exported);return 0;
}
