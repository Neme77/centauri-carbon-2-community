/* SPDX-License-Identifier: GPL-3.0-or-later
 * Local syscall doubles for the manager. No network or real /sys. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define NG_USB_SYSFS "usb"
#define NG_NET_SYSFS "net"
#define NG_RUN "run"
#define NG_STATE "state"
#define NG_WIFI_TABLE "202"
#define NG_WIFI_PRIORITY "22051"
#define NG_SELECTED_PRIORITY "22060"
enum {NG_WIFI, NG_ETHERNET, NG_STATIC, NG_DHCP, NG_WIFI_CONNECT, NG_WIFI_SAVED, NG_IP, NG_RESTORING};
typedef struct { int enabled,method,prefix; char ssid[33],ip[16],gateway[16]; } ng_iface;
typedef struct { int managed,selected,ethernet_support; ng_iface link[2]; } ng_config;
typedef struct { int present,method,prefix; char ip[16],gateway[16]; } ng_lease;
typedef struct { int op,phase,proof_interface,previous_network,target_network; char boot[40]; } ng_journal;
static ng_config cfg={1,0,1,{{1,NG_STATIC,24,"lab","192.0.2.1","192.0.2.254"},{.enabled=1,.method=NG_DHCP}}};
static int usb,root=1,lan,wlan=1,err,partial,broken,idx,lease,lease_error,now,carrier;
static int loads,prep[2],routes=15,updates,profile_checks,refuse,hot,complete,denied,clock_error;
struct stat { int st_mode; };
#define S_ISDIR(x) ((x)==1)
static int stat(const char *p,struct stat *st) { (void)p; st->st_mode=1;return wlan?0:-1; }
static int lstat(const char *p,struct stat *st){
 (void)st;
 if (strstr(p,"lease")) {errno=lease_error?EIO:ENOENT;return lease?0:-1;}
 errno=err?EIO:ENOENT;return lan?0:-1;
}
typedef int DIR;
static DIR *opendir(const char *s){(void)s;idx=0;return broken?NULL:&idx;}
struct dirent {const char *d_name;};
static struct dirent *readdir(DIR *d){
 static struct dirent v[]={{"."},{".."},{"1-2:1.0"},{"1-2"},{"usb1"},{"2-3"},{"2-4"}};
 (*d)++;
 if (*d==5&&!root) (*d)++;
 if (*d>5+usb){if(partial)errno=EIO;return NULL;}
 return v+*d-1;
}
static int closedir(DIR *d){(void)d;return 0;}
static int ng_usb_attribute(const char *p,const char *k,char *out,size_t cap){
 int vendor=!strcmp(k,"idVendor");
 if(denied&&!strcmp(p,"1-2"))return 0;
 snprintf(out,cap,"%s",!strcmp(p,"usb1")?(vendor?"1d6b\n":"0002\n"):
   !strcmp(p,"1-2")?(vendor?"0bda\n":"8179\n"):(vendor?"0bda\n":"8153\n"));
 return 1;
}
static int ng_lease_load(int i,ng_lease *l){
 *l=(ng_lease){i?lease:1,NG_STATIC,24,"192.0.2.1","192.0.2.254"};return 1;
}
#include "wifi_first.h"
static int ng_effective_config(ng_config *c){*c=cfg;return 1;}
static int ng_config_load(ng_config *c,int *p){*p=1;return ng_effective_config(c);}
static int ng_check_profile(const char *s){assert(!strcmp(s,"boot"));profile_checks++;return !refuse;}
static int ng_prepare_link(int i,const ng_iface *c,int a,int b){
 (void)c;(void)a;(void)b;prep[i]++;return 1;
}
static int ng_iface_ready(int i,int j){(void)i;(void)j;return 1;}
static int ng_read_journal_required(ng_journal *j,int *p){*j=(ng_journal){0};*p=0;return 1;}
static int ng_atomic(const char *d,const char *n,const char *v,int k){
 (void)d;(void)v;(void)k;complete+=!strcmp(n,"boot.complete");return 1;
}
static int ng_command(const char *s,...){(void)s;updates++;return 1;}
static int ng_wifi_ssid(char *v){strcpy(v,"lab");return 1;}
static int ng_boot_id(char *b){memset(b,'a',36);b[36]=0;return 1;}
static int ng_load_drivers(void){loads++;return 1;}
static int ng_runtime_ready(void){return 1;}
static int ng_read_file(const char *p,char *out,size_t cap,size_t *len,int secret){
 assert(!strcmp(p,NG_RUN "/boot.complete") && cap>=37 && secret);
 if(!complete)return 0;
 *len=36;return ng_boot_id(out);
}
static int sw_associated(const ng_iface *c){(void)c;return 1;}
static int sw_read(const ng_iface *c,const char *s,const char *a){
 (void)c;(void)s;(void)a;if(clock_error)usb=1;return updates?15:routes;
}
#define ng_now() now
#define poll(f,n,t) ((void)(now+=(t)))
#define ng_event(x) ((void)0)
#define ng_carrier(i) carrier
#define ng_config_valid(c) 1
#define ng_directory(d) 1
#define ng_lock(n,t) 1
#define close(n) ((void)0)
#define ng_configure_routes(c) 1
#define ng_resolver_selected(c) 1
#define ng_set_mode(c) 1
#define ng_policy_refresh() 1
#define ng_disable_link(i) 1
#define ng_runtime_repair(j) 1
#define ng_subnet(b,i,p) strcpy(b,"192.0.2.0/24")
#define sw_addr(c) 1
#define ng_rule_add(n,a,t) (++updates)
#define ng_wifi_connected(i) 1
#define ng_phase_active(j) 0
#define ng_ready_watch(j) 1
#define ng_wpa_available() 1
#define ng_restore(j,k,t) 1
#define ng_sysctl_iface(i,k,f,v) 1
#define ng_name(i) "cc2lan0"
#define ng_raw_runtime_markers() 1
static int ng_mark_qualified(void){if(hot)usb=1;return 1;}
#define ng_blob_write(...) 1
#define if_nametoindex(n) (!strcmp((n),"wlan0") ? wlan : lan)
#define pid_t int
#include "branches.inc"
int main(int argc,char **argv){
  assert(argc==2);
  switch(atoi(argv[1])){
  case 0: // absent LAN skips 35 s camera wait, keeps profile gate and Wi-Fi
    now=0;assert(ng_wait_camera_link() && !now);
    assert(ng_boot_run()&&complete&&profile_checks==1&&!loads&&!prep[1]&&prep[0]==1);break;
  case 1: // plugged with no carrier still waits
    usb=1;assert(!ng_wait_camera_link()&&now==35000);
    assert(ng_boot_run()&&loads==1&&prep[1]==1);break;
  case 2: // selected LAN is never deferred
    cfg.selected=NG_ETHERNET;assert(!ng_wait_camera_link()&&now==35000);
    assert(ng_boot_run()&&loads==1&&prep[1]==1);break;
  case 3: // unreadable, incomplete or missing USB trees are ambiguous
    broken=1;assert(!ng_defer_secondary_lan(&cfg));
    broken=0;partial=1;assert(!ng_defer_secondary_lan(&cfg));
    partial=0;root=0;assert(!ng_defer_secondary_lan(&cfg));
    root=1;denied=1;assert(!ng_defer_secondary_lan(&cfg));break;
  case 4: // bound interface and filesystem errors keep normal checks
    lan=1;assert(!ng_defer_secondary_lan(&cfg)&&sw_start_check(0));
    lan=0;err=1;assert(!ng_defer_secondary_lan(&cfg));
    err=0;wlan=0;assert(!ng_defer_secondary_lan(&cfg));break;
  case 5: // duplicate RTL8153 never qualifies as missing
    usb=2;assert(!ng_defer_secondary_lan(&cfg));break;
  case 6: // attach between camera check and profile application
    hot=1;assert(ng_boot_run()&&!loads&&prep[1]==1);break;
  case 7: // wired lease or unreadable lease blocks static repair
    lease=1;assert(!sw_selected(&cfg));lease=0;lease_error=1;
    assert(!sw_selected(&cfg)&&!updates);break;
  case 8: // Wi-Fi only route repair is allowed when Ethernet is absent
    routes=7;assert(sw_start_check(0)&&sw_reconcile(&cfg,1)==1&&updates==1);break;
  case 9: // concurrent insertion before route mutation
    routes=7;clock_error=1;assert(sw_reconcile(&cfg,1)==SW_RETRY&&!updates);break;
  case 10: // ambiguous routes never repaired
    routes=SW_CONFLICT;assert(sw_reconcile(&cfg,1)==SW_CONFLICT&&!updates);break;
  case 11: // DHCP skips the static event path
    cfg.link[0].method=NG_DHCP;assert(!sw_start_check(0)&&ng_boot_run()&&complete&&!updates);break;
  case 12: // no driver bypass in manual transactions
    { ng_journal j={0};assert(ng_apply_config(&cfg,&j,1,0)&&prep[1]); } break;
  case 13: // invalid compatibility profile remains blocking
    refuse=1;assert(!ng_boot_run()&&!complete&&profile_checks==1&&!prep[0]);break;
  case 14: // support switched off and unmanaged settings stay untouched
    cfg.ethernet_support=0;assert(!ng_defer_secondary_lan(&cfg));
    cfg.ethernet_support=1;cfg.managed=0;assert(!ng_defer_secondary_lan(&cfg));break;
  case 15: // a second worker in this boot must not apply Wi-Fi again
    assert(sw_start_check(1)&&ng_boot_run()&&complete==1&&prep[0]==1);
    assert(ng_boot_run()&&complete==1&&prep[0]==1&&profile_checks==1);break;
  default:return 1;
  }
  return 0;
}
