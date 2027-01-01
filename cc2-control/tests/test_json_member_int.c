#define main cc2_main_original
#include "../src/main.c"
#undef main
#include <assert.h>
#include <limits.h>

/* cc2_json_int reads a JSON integer member, wherever the service reads one (queue, plates, spools, history,
 * Canvas status). A number outside the range of int, a float, or invalid JSON is "not present" (returns 0 and
 * leaves the target alone), as a missing member is. */
static int read_member(const char *value,int *out){
    char object[1024];
    int n=snprintf(object,sizeof(object),"{\"k\":%s}",value);
    assert(n>0&&(size_t)n<sizeof(object));
    yyjson_doc *doc=cc2_json_parse(object,(size_t)n);
    if(!doc)return 0;
    int ok=cc2_json_int(yyjson_doc_get_root(doc),"k",out);
    yyjson_doc_free(doc);
    return ok;
}
static void expect_value(const char *value,int expected){
    int out=12345;
    if(!read_member(value,&out)||out!=expected){fprintf(stderr,"FAIL: \"%s\" must read %d (got %d)\n",value,expected,out);exit(1);}
}
static void expect_absent(const char *value){
    int out=12345;
    if(read_member(value,&out)||out!=12345){fprintf(stderr,"FAIL: \"%s\" must be absent (read %d)\n",value,out);exit(1);}
}
int main(void){
    expect_value("0",0);expect_value("7",7);expect_value("-5",-5);
    expect_value("2147483647",INT_MAX);expect_value("-2147483648",INT_MIN);
    expect_value(" 7",7); /* whitespace after colon */
    expect_absent("007"); /* leading zero is invalid JSON */
    expect_absent("12abc"); /* trailing garbage is invalid JSON */
    expect_absent("1.9"); /* floats are rejected by strict integer reader */
    expect_absent("2147483648");expect_absent("-2147483649");expect_absent("4294967296");expect_absent("4294967297");
    expect_absent("9223372036854775807");expect_absent("9223372036854775808");expect_absent("-9223372036854775809");
    char longer[600];memset(longer,'9',500);longer[500]=0;expect_absent(longer);
    longer[0]='-';expect_absent(longer);
    expect_absent("-");expect_absent("-x");expect_absent("");expect_absent(" ");expect_absent("null");expect_absent("\"5\"");
    yyjson_doc *empty=cc2_json_parse("{}",2);assert(empty);
    int out=1;assert(!cc2_json_int(yyjson_doc_get_root(empty),"k",&out)&&out==1);
    yyjson_doc_free(empty);
    /* Duplicate-key rejection */
    yyjson_doc *dup=cc2_json_parse("{\"a\":1,\"a\":2}",13);assert(dup);
    assert(!cc2_json_no_dup_keys(yyjson_doc_get_root(dup)));
    yyjson_doc_free(dup);
    yyjson_doc *nodup=cc2_json_parse("{\"a\":1,\"b\":{\"c\":2,\"d\":3}}",25);assert(nodup);
    assert(cc2_json_no_dup_keys(yyjson_doc_get_root(nodup)));
    yyjson_doc_free(nodup);
    /* Oversized object (> CC2_JSON_MAX_OBJ_KEYS) is rejected to bound O(n^2) dup-key check */
    {
        char big[4096]; size_t pos=0;
        big[pos++]='{';
        for(int i=0;i<=CC2_JSON_MAX_OBJ_KEYS;i++){
            pos+=(size_t)snprintf(big+pos,sizeof(big)-pos,"%s\"k%d\":%d",i?",":"",i,i);
        }
        big[pos++]='}'; big[pos]=0;
        yyjson_doc *bdoc=cc2_json_parse(big,pos); assert(bdoc);
        assert(!cc2_json_no_dup_keys(yyjson_doc_get_root(bdoc)));
        yyjson_doc_free(bdoc);
    }
    /* extract_json_string handles whitespace around colon and standard escapes */
    char sbuf[64];
    assert(extract_json_string("{\"name\" : \"hello\\nworld\"}","name",sbuf,sizeof(sbuf))==1);
    assert(strcmp(sbuf,"hello\nworld")==0);
    assert(extract_json_string("{\"name\":\"a\\u00e9b\"}","name",sbuf,sizeof(sbuf))==1);
    assert(strcmp(sbuf,"a\xc3\xa9""b")==0);
    assert(extract_json_string("{\"other\":\"x\"}","name",sbuf,sizeof(sbuf))==0);
    puts("PASS: cc2_json_int range, duplicate keys and extract_json_string");
    return 0;
}
