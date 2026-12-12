/* Read-only admission before archiving an inactive component for a new native
 * firmware. Reuse the journal decoder and base-update policy; never rewrite or
 * rebind a journal, open a serial device, or infer stock from missing evidence. */
#define _GNU_SOURCE
#include "journal.h"
#include "../transfer/app_transfer.h"
#include <stdio.h>
#include <stdlib.h>

static int absent(int directory,const char *name) {
    struct stat value;
    return fstatat(directory,name,&value,AT_SYMLINK_NOFOLLOW)<0&&errno==ENOENT;
}
int main(int argc,char **argv) {
    if(geteuid()!=0||argc!=2)return 2;
    int directory=open(argv[1],O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(!cl_private(directory,1,0)){if(directory>=0)close(directory);return 125;}
    int okay=absent(directory,"lifecycle.next")&&absent(directory,"activation-request");
    if(okay&&absent(directory,"lifecycle")) {
        okay=absent(directory,"enabled");
    }else if(okay) {
        struct cl_store store={directory,-1};
        struct cl_record record;
        okay=cl_store_read(&store,&record)&&cl_update_allowed(record.phase,0,0);
        if(okay&&record.phase==CL_STOCK)okay=absent(directory,"enabled");
        if(okay&&record.phase==CL_DISABLED) {
            unsigned char *backup=malloc(AP_SIZE);
            int fd=openat(directory,"original-stock-44.bin",O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);
            okay=backup&&cl_private(fd,0,AP_SIZE)&&cl_io(fd,backup,AP_SIZE,0)&&ap_image(backup,AP_SIZE,0);
            if(fd>=0)close(fd);
            free(backup);
        }
    }
    close(directory);
    if(!okay){fputs("RFID_BASE_UPDATE_REQUIRES_VERIFIED_STOCK_RETAIN_COMPONENT_AND_JOURNAL\n",stderr);return 125;}
    puts("RFID_INACTIVE_COMPONENT_MAY_BE_ARCHIVED_JOURNAL_UNCHANGED_NO_CANVAS_ACTION");
    return 0;
}
