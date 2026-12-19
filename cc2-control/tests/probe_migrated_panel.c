/* Executed only in a private Linux fixture. No printer paths, serial or service entry. */
#define _GNU_SOURCE
#include <assert.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "../src/sha256.h"
#define CC2_PANEL_ABI2 1
#define CC2_RFID_NATIVE_ROOT "rfid"
#define CC2_BASE_API_ROOT "api"
#define CC2_RFID_OWNER_UID geteuid()
#define CC2_RFID_HELPER "legacy-do-not-use"
#define CC2_RFID_HELPER_SHA "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
#define CL_MIGRATION_TARGET "rom-pin"
static int fixture_api(const char *s){return s&&strlen(s)==64;}
#define CC2_RFID_PANEL_ABI_SELF fixture_api
#include <errno.h>
#define CC2_RF_DOWN ""
#define CC2_RF_UDS ""
#define CC2_RFID_READY ""
#include "../src/rfid_runtime.h"
int main(void){
    if(geteuid()!=0 || access("fixture-only",F_OK))return 125;
    rfid_runtime m=rfid_runtime_get(1);
    char path[512],digest[65];
    const int helper=rfid_runtime_helper(path,sizeof(path),digest,1);
    printf("%d %d %llu %d %d %d\n",m.mode,m.phase,(unsigned long long)m.generation,
           m.active,rfid_runtime_allowed(1),helper&&!strcmp(path,"api/capture"));
    return 0;
}
