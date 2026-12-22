/* Offline integration fixture. All device, file, process and command calls
 * below use synthetic data only. Each scenario starts in a fresh process. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <linux/rtnetlink.h>
#include <net/if.h>
#include <stdarg.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "types.inc"
#define NG_RUN "/run/test"
#define NG_IDLE 0
#define BOOT "00000000-0000-0000-0000-000000000001"
#define TEST_IP "192.0.2.41"
#define PEER "192.0.2.42"
#define GW "192.0.2.1"
#define NET "192.0.2.0/24"
#define EQ(a,b) (!strcmp((a),(b)))
typedef struct { int phase; } ng_journal;
typedef struct { int readable; } ng_usb_profile;
static ng_config c;
static ng_lease leases[2];
static int lan, peer, assigned, bits, edits, logged, lose, fault, waits, launches, busy;
static int ticks, queued, socket_count;
static const char *table, *dev, *priority;
static union { struct nlmsghdr h; unsigned char data[256]; } msg;
enum { WRONG_SSID=1, UNBOUND, DENIED, NO_LINK, NO_LEASE, CLAIMED, BAD_MASK,
       BAD_OWNER, BAD_ARP, GLOBAL_ARP, LOST_RULES, LOST_TABLE, STAGED, FOREIGN,
       DUPLICATE, BAD_PEER, PEER_MISSING, CHANGE, TORN, PROFILE, UNQUALIFIED,
       NOT_BOOTED, JOURNAL, LOCK, STALE, PRELOCAL, OUTAGE, SHORT, LOCK_LEASE };
static int ng_iface_valid(const ng_iface *p) {return !!p;}
static int ng_config_load(ng_config *out,int *present){*out=c;*present=1;return 1;}
static int ng_effective_config(ng_config *out){*out=c;if(fault==PROFILE)out->link[0].prefix++;return 1;}
static int ng_read_journal_required(ng_journal *j,int *e){*e=1;j->phase=fault==JOURNAL;return 1;}
static int ng_boot_id(char *p){strcpy(p,BOOT);return 1;}
static int ng_qualified_this_boot(void){return fault!=UNQUALIFIED;}
static int ng_lock(const char *n,int block){
  assert(!block);
  return EQ(n,"operation.lock") ? (fault==LOCK?-1:3) : (fault==LOCK_LEASE?-1:4);
}
#define close(fd) ((void)(fd))
#define ng_atomic(...) (0)
#define sw_reconcile(...) (-1)
static int ng_lease_load(int i, ng_lease *l){*l=leases[i];return fault!=NO_LEASE;}
static int ng_defer_secondary_lan(const ng_config *p){return !lan && p->ethernet_support;}
static int fake_stat(const char *path){
  assert(strstr(path,".lease"));
  if(!lan && !leases[1].present){errno=ENOENT;return -1;}
  return 0;
}
#define lstat(p,s) ((void)(s),fake_stat(p))
static unsigned fake_index(const char *name){
  if(EQ(name,"wlan0")) return 5;
  assert(EQ(name,"cc2lan0"));
  return lan ? (fault==CHANGE && waits ? 10 : 9) : 0;
}
#define if_nametoindex fake_index
static int sw_associated(const ng_iface *p){return EQ(p->ssid,"fixture") && fault!=WRONG_SSID;}
static ng_usb_profile ng_usb_observe(void){assert(lan);return (ng_usb_profile){1};}
#define ng_usb_allowed(p) (fault!=DENIED)
#define ng_usb_bound(p) (fault!=UNBOUND)
#define ng_carrier(i) (fault!=NO_LINK)
static void ng_subnet(char *p,const char *ip,int prefix){assert(EQ(ip,TEST_IP)&&prefix==24);strcpy(p,NET);}
static int audits,missing;
static void ng_event(const char *event){
  if(EQ(event,"static_audit_verified")||EQ(event,"static_audit_repaired")){audits++;return;}
  if(!strncmp(event,"static_audit_",13)){
    char expected[64];
    snprintf(expected,sizeof(expected),"static_audit_%s_missing_%02x",c.selected?"lan":"wifi",
             (unsigned)(31 & ~(bits|(assigned?16:0))));
    assert(EQ(event,expected));missing++;return;
  }
  assert(EQ(event,c.selected?"static_lan_recovered":"static_wifi_recovered"));logged++;
}
static int ng_read_file(const char *path,char *p,size_t cap,size_t *size,int secret) {
  const char *s = "1\n";
  if (EQ(path,NG_RUN "/boot.complete")) { if(fault==NOT_BOOTED)return 0; s=BOOT; }
  else if(EQ(path,NG_RUN "/static.pending"))return 0;
  else if(EQ(path,NG_RUN "/routing.owned")){assert(secret);if(fault==BAD_OWNER)return 0;}
  else if(EQ(path,"/proc/sys/net/ipv4/conf/all/arp_ignore"))s=fault==GLOBAL_ARP?"8\n":"0\n";
  else {assert(!secret && strstr(path,dev) && strstr(path,"arp_ignore"));if(fault==BAD_ARP)s="0\n";}
  *size=strlen(s);assert(*size<cap);strcpy(p,s);return 1;
}
static struct ifaddrs addrs[2];
static struct sockaddr_in ips[2], mask;
static int fake_addresses(struct ifaddrs **list) {
  mask.sin_family=AF_INET;
  mask.sin_addr.s_addr=fault==BAD_MASK?0:UINT32_MAX;
  *list=NULL;
  for(int j=0;j<2;j++) {
    if(j ? !peer : !assigned)continue;
    ips[j].sin_family=AF_INET;
    ips[j].sin_addr.s_addr=j && fault!=CLAIMED ? 42 : 41;
    addrs[j].ifa_name=(char *)ng_name(c.selected ^ j);
    addrs[j].ifa_addr=(struct sockaddr *)&ips[j];
    addrs[j].ifa_netmask=(struct sockaddr *)&mask;
    addrs[j].ifa_next=*list;
    *list=addrs+j;
  }
  return 0;
}
#define getifaddrs fake_addresses
#define freeifaddrs(x) ((void)(x))
#define inet_ntop(af,ip,out,n) strcpy(out, ((struct in_addr*)(ip))->s_addr==42?PEER:TEST_IP)
#define poll(a,b,n) ((void)(waits+=((n)==200)))
static void append(char *buf,const char *s){strcpy(buf+strlen(buf),s);}
static void show_rules(char *s) {
  strcpy(s,fault==PRELOCAL?"0: from all lookup prelocal\n1: from all lookup local\n":"0: from all lookup local\n");
  if(fault==STAGED)append(s,"22059: from all lookup 201\n");
  if(peer && fault!=PEER_MISSING)append(s,fault==BAD_PEER?"22051: from 192.0.2.99 lookup 202\n":
    c.selected ? "22051: from " PEER "/32 lookup 202\n":"22050: from " PEER " lookup 201\n");
  if(bits&4)append(s,c.selected?"22050: from " TEST_IP " lookup 201\n":"22051: from " TEST_IP "/32 lookup 202\n");
  if(bits&8)append(s,c.selected?"22060: from all lookup 201\n":"22060: from all lookup 202\n");
  if(fault==DUPLICATE)append(s,"22060: from all lookup 201\n");
  append(s,"32766: from all lookup main\n");
}
static int change(int bit) {
  assert(!(bit & bits));
  edits++;
  if(!lose)bits|=bit;
  return fault!=TORN;
}
static int ng_rule_add(const char *pr,const char *src,const char *tb) {
  assert(EQ(tb,table) && (bits&3)==3 && assigned);
  if(EQ(pr,priority)){assert(EQ(src,TEST_IP "/32"));return change(4);}
  assert(EQ(pr,"22060") && EQ(src,"all") && (bits&4));return change(8);
}
static int ng_command(const char *cmd,char *out,size_t cap,int timeout,...) {
  const char *v[20];int n=0;
  va_list args;
  va_start(args,timeout);
  while(n<20 && (v[n]=va_arg(args,const char*)))n++;
  va_end(args);
  assert(EQ(cmd,"ip") && timeout==2 && n>=3 && n<20 && EQ(v[0],"-4"));
  if(out) {
    assert(cap==8192 && EQ(v[2],"show"));*out=0;
    if(EQ(v[1],"rule")){assert(n==3);show_rules(out);return fault!=LOST_RULES;}
    assert(n==5 && EQ(v[1],"route") && EQ(v[3],"table") && EQ(v[4],table));
    if(fault==SHORT){memset(out,' ',cap-1);out[cap-1]=0;return 1;}
    if(fault==FOREIGN)append(out,"default via 192.0.2.254 dev wlan1\n");
    if(bits&1)append(out,c.selected?NET " dev cc2lan0 scope link src " TEST_IP "\n":NET " dev wlan0 scope link src " TEST_IP "\n");
    if(bits&2)append(out,!*c.link[c.selected].gateway?"unreachable default\n":
      c.selected?"default via " GW " dev cc2lan0 src " TEST_IP "\n":"default via " GW " dev wlan0 src " TEST_IP "\n");
    return fault!=LOST_TABLE;
  }
  assert(!cap && EQ(v[2],"add"));
  if(EQ(v[1],"addr")) {
    assert(n==6 && !assigned && waits==1 && EQ(v[3],TEST_IP "/32") && EQ(v[4],"dev") && EQ(v[5],dev));
    assigned=1;edits++;return 1;
  }
  assert(assigned && EQ(v[1],"route") && EQ(v[n-2],"table") && EQ(v[n-1],table));
  if(EQ(v[3],NET)){
    assert(n==12 && EQ(v[4],"dev") && EQ(v[5],dev) && EQ(v[6],"scope") &&
      EQ(v[7],"link") && EQ(v[8],"src") && EQ(v[9],TEST_IP));
    return change(1);
  }
  assert(bits&1);
  if(*c.link[c.selected].gateway)assert(n==12 && EQ(v[3],"default") && EQ(v[4],"via") &&
       EQ(v[5],GW) && EQ(v[6],"dev") && EQ(v[7],dev) && EQ(v[8],"src") && EQ(v[9],TEST_IP));
  else assert(n==7 && EQ(v[3],"unreachable") && EQ(v[4],"default"));
  return change(2);
}
static int sw_subscribe(void){return ++socket_count==1 && fault==OUTAGE ? -1 : 7;}
static int sw_start_check(int audit);
static ssize_t fake_receive(void *p,struct sockaddr *from) {
  if(!queued){errno=EAGAIN;return -1;}
  struct sockaddr_nl *nl=(struct sockaddr_nl*)from;
  nl->nl_family=AF_NETLINK;
  nl->nl_pid=queued==2?333:0;
  queued=0;
  memcpy(p,msg.data,msg.h.nlmsg_len);
  return msg.h.nlmsg_len;
}
#define recvfrom(fd,p,n,flags,from,len) fake_receive(p,from)
#define waitpid(pid,s,f) ((void)(s),0)
#define app_update_active() (busy)
#define connections_busy() (0)
#include "links.inc"
static int sw_start_check(int audit){
  if(!check_selected(audit))return 0;
  launches++;
  return sw_late_check(audit)==75?-1:0;
}
static void notice(unsigned type, unsigned index,int state) {
  memset(&msg,0,sizeof(msg));
  msg.h.nlmsg_type=type;
  msg.h.nlmsg_len=NLMSG_LENGTH(32);
  if(type==RTM_NEWNEIGH){
    struct ndmsg *p=NLMSG_DATA(&msg.h);
    p->ndm_family=AF_INET;p->ndm_ifindex=index;p->ndm_state=state;
  }else if(type==RTM_NEWLINK){
    struct ifinfomsg *p=NLMSG_DATA(&msg.h);
    p->ifi_index=index;p->ifi_flags=IFF_RUNNING;
  }else if(type==RTM_DELROUTE){
    struct rtmsg *p=NLMSG_DATA(&msg.h);
    p->rtm_table=index;p->rtm_family=AF_INET;
  }else{
    struct ifaddrmsg *p=NLMSG_DATA(&msg.h);
    p->ifa_index=index;p->ifa_family=AF_INET;
  }
  queued=1;
}
static void config(int wired,int dual) {
  c.schema=1;c.managed=1;c.selected=wired;c.ethernet_support=1;
  lan=wired||dual;peer=dual;assigned=1;bits=15;
  dev=wired?"cc2lan0":"wlan0";table=wired?"201":"202";priority=wired?"22050":"22051";
  for(int i=0;i<2;i++){
    ng_iface *p=c.link+i;
    p->enabled=1;p->method=NG_STATIC;p->prefix=24;
    strcpy(p->ip,wired==i?TEST_IP:PEER);strcpy(p->gateway,GW);
    if(!i)strcpy(p->ssid,"fixture");
    leases[i].present=dual || wired==i;leases[i].method=NG_STATIC;leases[i].prefix=24;
    strcpy(leases[i].ip,p->ip);strcpy(leases[i].gateway,GW);
  }
}
static void restored(int expected){
  assert(check_selected(0) && sl_static(&c));
  assert(sw_late_check(0)==0 && bits==15 && assigned && logged==1 && edits==expected);
  assert(sw_late_check(0)==0 && logged==1 && edits==expected);
}
static void advance(int ms) {
  ticks+=ms;
  sw_tick(ticks);
}
int run_case(int n) {
  long long due=0;
  switch(n) {
  case 0: // Wi-Fi selected, LAN enabled with no hardware, ARP failure after IPv4 and policy loss
    config(0,0);assigned=bits=0;
    notice(RTM_NEWNEIGH,5,NUD_FAILED);
    assert(!sl_relevant(&msg.h,msg.h.nlmsg_len,0,0,100,&due));
    assert(sl_relevant(&msg.h,msg.h.nlmsg_len,5,0,100,&due));
    restored(5);break;
  case 1: // LAN address and policy lost on carrier return
    config(1,0);assigned=bits=0;notice(RTM_NEWLINK,9,0);
    assert(!sl_relevant(&msg.h,msg.h.nlmsg_len,5,0,100,&due) && sl_relevant(&msg.h,msg.h.nlmsg_len,5,9,100,&due));
    restored(5);break;
  case 2: // Dual static Wi-Fi, retain wired source rule in the same subnet
    config(0,1);bits=5;restored(2);break;
  case 3: // Dual static Ethernet, retain Wi-Fi source with /32 notation
    config(1,1);bits=9;restored(2);break;
  case 4: // DHCP peer retained while repairing selected static LAN
    config(1,1);c.link[0]=(ng_iface){.enabled=1};leases[0].method=NG_DHCP;
    bits=11;restored(1);break;
  case 5: // LAN has no gateway, prelocal plus local policy
    config(1,0);bits=13;c.link[1].gateway[0]=leases[1].gateway[0]=0;
    fault=PRELOCAL;restored(1);break;
  case 6: // LAN delayed lease, loss of eligibility, mismatched peer and ownership guards
    config(1,1);bits=12;
    for(int f=UNBOUND;f<=SHORT;f++) {
      if(f==CHANGE || f==TORN || f==PRELOCAL || f==STALE || f==OUTAGE)continue;
      fault=f;sw_late_check(0);assert(!edits && !logged);
    }
    fault=LOCK_LEASE;assert(sw_late_check(0)==75 && !edits);break;
  case 7: // Dual LAN unplug and re-enumeration between two empty address reads
    config(1,1);assigned=0;fault=CHANGE;
    assert(sw_late_check(0)==75 && waits==1 && !edits);break;
  case 8: // Foreign SSID or changed static lease during a dual Wi-Fi session
    config(0,1);bits=7;fault=WRONG_SSID;
    assert(sw_late_check(0)==75 && !edits);fault=0;leases[0].prefix=16;
    assert(sw_late_check(0)==1 && !edits);break;
  case 9: // Failed readback and failed addition never report recovery
    config(1,1);bits=0;lose=1;
    assert(sw_late_check(0)==75 && edits==1 && !logged);
    fault=TORN;assert(sw_late_check(0)==75 && edits==2 && !logged);break;
  case 10: // No recovery on invalid, stale, incomplete, IPv6 or unrelated neighbour messages
    config(1,0);
    for(int i=0;i<5;i++){
      notice(RTM_NEWNEIGH,i==2?12:9,i==0?NUD_STALE:i==1?NUD_INCOMPLETE:NUD_FAILED);
      if(i==3)((struct ndmsg*)NLMSG_DATA(&msg.h))->ndm_family=AF_INET6;
      if(i==4)msg.h.nlmsg_len=NLMSG_LENGTH(1);
      assert(!sl_relevant(&msg.h,msg.h.nlmsg_len,5,9,0,&due));
    }break;
  case 11: // Two-hour timeline, repeated ARP faults do not change healthy LAN, route event wins
    config(1,1);advance(1);advance(800);advance(7200000);
    assert(launches==1 && !edits);
    for(int i=0;i<30;i++){notice(RTM_NEWNEIGH,9,NUD_FAILED);advance(400);}
    assert(launches==2 && !edits && !logged);
    bits=13;notice(RTM_DELROUTE,201,0);
    assert(sl_relevant(&msg.h,msg.h.nlmsg_len,5,9,100,&due));
    advance(400);advance(800);
    assert(edits==1 && bits==15 && launches==3);break;
  case 12: // Wi-Fi print timeline, ignore non-kernel events, defer repair during an update
    config(0,0);advance(1);advance(800);advance(6600000);advance(800);
    assert(audits==1&&!edits); /* Finish the overdue startup audit first. */
    assigned=0;notice(RTM_DELADDR,5,0);queued=2;advance(400);advance(800);
    assert(!assigned && !edits);
    notice(RTM_DELADDR,5,0);busy=1;advance(400);advance(800);
    assert(!assigned && !edits);busy=0;advance(2000);
    assert(assigned && edits==1 && logged==1);break;
  case 13: // LAN socket unavailable at startup, resubscribe and revalidate after 60 seconds
    config(1,0);fault=OUTAGE;advance(1);advance(800);bits=3;
    advance(59200);advance(800);
    assert(socket_count==2 && edits==2 && logged==1);break;
  case 14: // Same address found on Wi-Fi stops a selected LAN recovery
    config(1,1);assigned=0;fault=CLAIMED;
    assert(sw_late_check(0)==1 && !edits);break;
  case 15: // Stale wired lease after unplug and Wi-Fi ARP event
    config(0,0);leases[1].present=1;bits=3;notice(RTM_NEWNEIGH,5,NUD_FAILED);
    advance(1);advance(800);assert(launches==1 && !edits && !logged);break;
  case 16: // Dual DHCP selected, static secondary remains untouched after failed ARP
    config(1,1);c.link[1]=(ng_iface){.enabled=1};notice(RTM_NEWNEIGH,9,NUD_FAILED);
    advance(1);advance(800);assert(!launches && !edits);break;
  case 17: // LAN scheduling after carrier loss stops after bounded retries
    config(1,0);advance(1);advance(800);
    advance(120000);advance(800);
    assert(audits==1 && launches==2 && !edits);
    bits=7;fault=NO_LINK;notice(RTM_DELRULE,0,0);advance(400);advance(800);
    for(int i=0;i<9;i++)advance(30000);
    assert(launches==2+6 && !edits);break;
  case 18: // No adapter, IP still assigned, neighbour failure reveals both missing routes
    config(0,0);advance(1);advance(800);advance(6600000);
    bits=12;notice(RTM_NEWNEIGH,5,NUD_FAILED);advance(400);advance(800);
    assert(bits==15 && launches==2 && !waits && edits==2 && logged==1);
    break;
  case 19: // No adapter, ARP failure with intact Wi-Fi leaves everything alone
    config(0,0);advance(1);advance(800);advance(7200000);
    notice(RTM_NEWNEIGH,5,NUD_FAILED);advance(400);advance(800);
    assert(launches==2 && bits==15 && assigned && !edits && !logged);
    break;
  case 20: // A batched Ethernet route loss must survive an ARP cooldown
    notice(RTM_NEWNEIGH,9,NUD_FAILED);
    due=60000;
    {
      struct nlmsghdr *next=(struct nlmsghdr *)(msg.data+NLMSG_ALIGN(msg.h.nlmsg_len));
      next->nlmsg_type=RTM_DELROUTE;
      next->nlmsg_len=NLMSG_LENGTH(sizeof(struct rtmsg));
      struct rtmsg *rt=NLMSG_DATA(next);
      rt->rtm_table=201;rt->rtm_family=AF_INET;
      assert(sl_relevant(&msg.h,NLMSG_ALIGN(msg.h.nlmsg_len)+next->nlmsg_len,5,9,100,&due));
    }
    break;
  case 21: // Return of verified carrier while a scheduled retry is pending
    config(1,1);fault=NO_LINK;bits=11;advance(1);advance(800);
    assert(!edits && launches==1);
    fault=0;notice(RTM_NEWLINK,9,0);advance(400);advance(1600);
    assert(launches==2 && bits==15 && edits==1 && logged==1);
    break;
  case 22: // all three timed audits, one verified repair and no further polling
    config(0,0);advance(1);advance(800);
    assert(!audits && launches==1);
    for(int sec=30;sec<=120;sec*=2){
      advance(sec*1000-ticks);
      if(sec==60)bits=13;
      advance(800);
    }
    assert(audits==3 && launches==4 && edits==1 && missing==1 && logged==1 && bits==15);
    advance(120000);
    assert(launches==4 && audits==3 && edits==1);break;
  default: assert(0);
  }
  return 0;
}
int main(int argc,char **argv){assert(argc==2);return run_case(atoi(argv[1]));}
