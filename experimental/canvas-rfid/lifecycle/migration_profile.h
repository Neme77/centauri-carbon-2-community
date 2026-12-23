/* Host-only profile bridge. The lifecycle file is never rewritten by a base
 * migration. The original signed-off ACTIVE record and its profile remain
 * private provenance; the new profile is pinned by the immutable firmware.
 * This is not a transfer receipt or new-host live/Canvas observation. */
#ifndef CC2_BASE_MIGRATION_PROFILE_H
#define CC2_BASE_MIGRATION_PROFILE_H
#include "journal.h"
#ifndef CL_MIGRATION_TARGET
#define CL_MIGRATION_TARGET "/rom/opt/inst/cc2-rfid-base-migration/target-profile.sha256"
#endif
static inline int cl_migration_read(int parent,const char *name,unsigned char *out,
                                    size_t maximum,size_t *length) {
    int fd=openat(parent,name,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);
    struct stat st;
    int okay=fd>=0&&!fstat(fd,&st)&&st.st_size>0&&(uint64_t)st.st_size<=maximum&&
        cl_private(fd,0,st.st_size)&&cl_io(fd,out,(size_t)st.st_size,0);
    if(okay)*length=(size_t)st.st_size;
    if(fd>=0)close(fd);
    return okay;
}
static inline void cl_plan_hex(const struct cl_record *record,char out[65]) {
    static const char hex[]="0123456789abcdef";
    for(unsigned i=0;i<32;i++){
        out[2*i]=hex[record->plan[i]>>4];out[2*i+1]=hex[record->plan[i]&15];
    }
    out[64]=0;
}
static inline int cl_migrated_profile_generation(struct cl_store *store,const struct cl_record *record,
                                                 const char *target,uint64_t *generation) {
    unsigned char raw[CL_RECORD_SIZE],profile[8192],receipt[256],pinned[65];
    size_t nr=0,np=0,nt=0,nc=0;char digest[65],origin[65],source[65],expected[256];
    struct cl_record anchor;sha256_state hash;
    /* /rom is the already authenticated, read-only firmware image. Keeping
     * the target there also avoids a self-hash cycle through recover-worker. */
    int catalog=open(CL_MIGRATION_TARGET,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);
    struct stat st;
    int okay=catalog>=0&&!fstat(catalog,&st)&&S_ISREG(st.st_mode)&&st.st_uid==0&&
        st.st_nlink==1&&!(st.st_mode&022)&&st.st_size==65&&cl_io(catalog,pinned,65,0)&&
        pinned[64]=='\n'&&strlen(target)==64&&!memcmp(pinned,target,64);
    if(catalog>=0)close(catalog);
    if(!okay)return 0;
    int proof=openat(store->directory,"base45-migration",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    okay=cl_private(proof,1,0)&&
        cl_migration_read(proof,"origin-lifecycle",raw,sizeof(raw),&nr)&&nr==sizeof(raw)&&
        cl_migration_read(proof,"origin-profile",profile,sizeof(profile),&np)&&
        cl_migration_read(proof,"committed",receipt,sizeof(receipt),&nt);
    if(proof>=0)close(proof);
    if(!okay)return 0;
    sha256_init(&hash);sha256_update(&hash,raw,CL_PAYLOAD_SIZE);sha256_hex(&hash,digest);
    if(memcmp(raw+CL_PAYLOAD_SIZE,digest,64)||!cl_decode(raw,&anchor)||
       anchor.phase!=CL_ACTIVE||record->generation<anchor.generation||
       memcmp(record->plan,anchor.plan,32)||memcmp(record->transaction,anchor.transaction,16))return 0;
    sha256_init(&hash);sha256_update(&hash,profile,np);sha256_hex(&hash,digest);
    cl_plan_hex(&anchor,source);
    if(strcmp(source,digest))return 0;
    sha256_init(&hash);sha256_update(&hash,raw,sizeof(raw));sha256_hex(&hash,origin);
    int n=snprintf(expected,sizeof(expected),"CC2_BASE45_PROFILE_BRIDGE_V1\n%s\n%s\n%s\n",origin,source,target);
    if(n<=0||(size_t)n>=sizeof(expected))return 0;
    nc=(size_t)n;
    if(nt!=nc||memcmp(receipt,expected,nc))return 0;
    if(generation)*generation=anchor.generation;
    return 1;
}
static inline int cl_migrated_profile(struct cl_store *store,const struct cl_record *record,
                                      const char *target) {
    return cl_migrated_profile_generation(store,record,target,NULL);
}
static inline int cl_record_profile_matches(struct cl_store *store,const struct cl_record *record,
                                            const char *target) {
    char source[65];cl_plan_hex(record,source);
    return !strcmp(source,target)||cl_migrated_profile(store,record,target);
}
#endif
