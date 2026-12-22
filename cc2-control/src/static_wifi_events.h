/* No external probes, background polling of Wi-Fi, or resident helper.
 * Kernel events are hints only. The pinned manager re-reads all state. */
#ifndef CC2_STATIC_WIFI_EVENTS_H
#define CC2_STATIC_WIFI_EVENTS_H
#if defined(__linux__) && defined(CC2_STATIC_WIFI_EVENTS)
#include <linux/rtnetlink.h>
#include <net/if.h>
typedef struct {
  long long next, earliest;
  unsigned attempts;
} sw_schedule;
static inline void sw_notice(sw_schedule *s, long long now) {
  if (!s->next || now + 800 < s->next) s->next = now + 800;
}
static inline void sw_retry(sw_schedule *s, long long now) {
  const int ms[] = {1500,3500,7000,14000,24000};
  if (!s->next && s->attempts < sizeof(ms)/sizeof(ms[0]))
    s->next = now + ms[s->attempts++];
}
/* CC2_R420_AUDIT_SCHEDULE */
static inline int sw_audit_due(unsigned *step, long long now) {
  static const int due[] = {30000,60000,120000};
  unsigned previous = *step;
  while (*step < sizeof(due)/sizeof(due[0]) && now >= due[*step]) ++*step;
  return previous != *step;
}
/* CC2_R420_AUDIT_END */
#include "static_events.h"
static int sw_subscribe(void) {
  int fd = socket(AF_NETLINK,SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK,NETLINK_ROUTE);
  if (fd < 0) return -1;
  struct sockaddr_nl address = {0};
  address.nl_family = AF_NETLINK;
  address.nl_groups = RTMGRP_LINK | RTMGRP_IPV4_IFADDR | RTMGRP_IPV4_ROUTE | RTMGRP_NEIGH;
#ifdef RTMGRP_IPV4_RULE
  address.nl_groups |= RTMGRP_IPV4_RULE;
#endif
  if (bind(fd,(struct sockaddr *)&address,sizeof(address))) {
    close(fd);
    return -1;
  }
  return fd;
}
static pid_t sw_start_check(int audit) {
  ng_config config;
  int present;
  if (!ng_config_load(&config,&present) || !present || !config.managed ||
      !ng_config_valid(&config) || config.link[config.selected].method != NG_STATIC ||
      (config.selected == NG_WIFI && !*config.link[NG_WIFI].ssid) ||
      !if_nametoindex(config.selected == NG_WIFI ? "wlan0" : "cc2lan0")) return 0;
  int helper = connections_program();
  if (helper < 3) {
    if (helper >= 0) close(helper);
    return -1;
  }
  long max = sysconf(_SC_OPEN_MAX);
  if (max < 0 || max > 65536) max = 65536;
  pid_t child = fork();
  if (!child) {
    int empty = open("/dev/null",O_RDWR);
    if (empty < 0 || dup2(empty,0)<0 || dup2(empty,1)<0 || dup2(empty,2)<0)
      _exit(126);
    for (int i=3;i<max;i++) if (i!=helper) close(i);
    char *args[] = {"control",audit ? "--static-audit" : "--static-event",NULL};
    char *env[] = {"PATH=/usr/sbin:/usr/bin:/sbin:/bin",NULL};
    fexecve(helper,args,env);
    _exit(127);
  }
  close(helper);
  return child;
}
static void sw_tick(long long now) {
  static int fd = -2;
  static long long sample, arp_due, reopen;
  static pid_t worker;
  static sw_schedule plan;
  if (now < sample) return;
  sample = now + 400;
  static unsigned audit_step;
  static int announced;
  if (!announced) {
    announced = 1;
    fprintf(stderr,"CC2_R420_CONTROL_LOOP uptime_ms=%lld\n",now);
  }
  static int audit_pending;
  if (sw_audit_due(&audit_step,now)) {
    audit_pending = 1;
    plan.attempts = 0;
    sw_notice(&plan,now);
  }
  if (fd == -2 || (fd == -1 && now >= reopen)) {
    fd = sw_subscribe();
    if (fd >= 0 || !reopen) sw_notice(&plan,now);
    if (fd < 0) {
      if (!reopen) fprintf(stderr,"Static IPv4 event socket unavailable\n");
      reopen = now + 60000;
    }
  }
  if (fd >= 0) {
    for (int i=0;i<8;i++) {
      union { struct nlmsghdr hdr; unsigned char data[4096]; } buf;
      struct sockaddr_nl sender = {0};
      socklen_t slen = sizeof(sender);
      ssize_t n = recvfrom(fd,buf.data,sizeof(buf.data),MSG_DONTWAIT|MSG_TRUNC,
                           (struct sockaddr *)&sender,&slen);
      if (n < 0) {
        if (errno == ENOBUFS) sw_notice(&plan,now);
        else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
          close(fd);
          fd = -1;
          reopen = now + 60000;
        }
        break;
      }
      if (slen != sizeof(sender) || sender.nl_family!=AF_NETLINK || sender.nl_pid) continue;
      if ((size_t)n > sizeof(buf.data) ||
          sl_relevant(&buf.hdr,(unsigned int)n,if_nametoindex("wlan0"),
                      if_nametoindex("cc2lan0"),now,&arp_due))
        sw_notice(&plan,now);
    }
  }
  if (worker > 0) {
    int status;
    pid_t pid = waitpid(worker,&status,WNOHANG);
    if (!pid || (pid < 0 && errno != ECHILD)) return;
    if (pid > 0 && WIFEXITED(status) && WEXITSTATUS(status)==75) sw_retry(&plan,now);
    else plan.attempts = 0;
    worker = 0;
  }
  if (!plan.next || now < plan.next || now < plan.earliest) return;
  plan.next = 0;
  plan.earliest = now + 2000;
  if (app_update_active() || connections_busy()) {
    sw_retry(&plan,now);
    return;
  }
  worker = sw_start_check(audit_pending);
  if (worker >= 0) audit_pending = 0;
  if (worker < 0) sw_retry(&plan,now);
}
#else
static inline void sw_tick(long long now) { (void)now; }
#endif
#endif
