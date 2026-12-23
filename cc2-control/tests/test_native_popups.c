/* Offline Linux fixture. Run with a private empty working directory only. */
#define _GNU_SOURCE
#include <sys/stat.h>
#include <assert.h>
#include "native_popups.h"
static void create_pref(const char *text, mode_t mode) {
    int fd=open("pref",O_CREAT|O_EXCL|O_WRONLY,0600);
    assert(fd>=0);
    assert(write(fd,text,strlen(text))==(ssize_t)strlen(text));
    assert(!fchmod(fd,mode) && !close(fd));
}
int main(int argc, char **argv) {
    assert(argc==3);
    popup_pref="pref";
    popup_gui=argv[1];
    popup_lib=argv[2];
    assert(access("pref",F_OK)==-1 && errno==ENOENT);
    assert(popup_available() && popup_available() && popup_read()==0);
    assert(popup_store(1) && popup_read()==1 && popup_store(1));
    struct stat s;
    assert(!lstat("pref",&s) && (s.st_mode&0777)==0600);
    assert(popup_store(0) && popup_read()==0 && !popup_store(2));
    assert(!rename("pref","saved") && !symlink("saved","pref"));
    assert(popup_read()==-1 && !popup_store(1) && !unlink("pref"));
    assert(!link("saved","pref") && popup_read()==-1 && !popup_store(1) && !unlink("pref"));
    create_pref("broken",0600);
    assert(popup_read()==-1 && !popup_store(1) && !unlink("pref"));
    create_pref(popup_on,0644);
    assert(popup_read()==-1 && !popup_store(0) && !unlink("pref"));
    popup_pref="saved";
    assert(popup_read()==0);
    popup_gui=argv[2];
    assert(!popup_available());
    puts("PREFERENCE_STORAGE_AND_PAIR_PASSED");
    return 0;
}
