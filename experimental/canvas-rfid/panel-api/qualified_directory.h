/* Closed stock /opt ancestry exception. Never relax descendant directories. */
#ifndef CC2_QUALIFIED_DIRECTORY_H
#define CC2_QUALIFIED_DIRECTORY_H
static inline int qg_directory(const struct stat *st,const char *path,size_t prefix){
    if(!S_ISDIR(st->st_mode)||st->st_uid!=0)return 0;
    if(!(st->st_mode&022))return 1;
    return prefix==4&&!strncmp(path,"/opt",4)&&(path[4]==0||path[4]=='/')&&st->st_gid==0&&(st->st_mode&07777)==0775;
}
#endif
