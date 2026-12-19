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
static inline int sw_relevant(struct nlmsghdr *h, unsigned int bytes, unsigned int wlan) {
  while (NLMSG_OK(h,bytes)) {
    if (h->nlmsg_type == NLMSG_OVERRUN) return 1;
    if ((h->nlmsg_type == RTM_NEWADDR || h->nlmsg_type == RTM_DELADDR) &&
        h->nlmsg_len >= NLMSG_LENGTH(sizeof(struct ifaddrmsg))) {
      struct ifaddrmsg *a = NLMSG_DATA(h);
      if (a->ifa_family == AF_INET && a->ifa_index == wlan) return 1;
    }
    if (h->nlmsg_type == RTM_NEWLINK &&
        h->nlmsg_len >= NLMSG_LENGTH(sizeof(struct ifinfomsg))) {
      struct ifinfomsg *l = NLMSG_DATA(h);
      if ((unsigned)l->ifi_index == wlan && (l->ifi_flags & IFF_RUNNING))
        return 1;
    }
    if (h->nlmsg_type == RTM_DELROUTE &&
        h->nlmsg_len >= NLMSG_LENGTH(sizeof(struct rtmsg))) {
      struct rtmsg *r = NLMSG_DATA(h);
      if (r->rtm_family == AF_INET && r->rtm_table == 202) return 1;
    }
    if (h->nlmsg_type == RTM_DELRULE) return 1;
    if (NLMSG_ALIGN(h->nlmsg_len) > bytes) break;
    h = NLMSG_NEXT(h,bytes);
  }
  return 0;
}
static int sw_subscribe(void) {
  int fd = socket(AF_NETLINK,SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK,NETLINK_ROUTE);
  if (fd < 0) return -1;
  struct sockaddr_nl address = {0};
  address.nl_family = AF_NETLINK;
  address.nl_groups = RTMGRP_LINK | RTMGRP_IPV4_IFADDR | RTMGRP_IPV4_ROUTE;
#ifdef RTMGRP_IPV4_RULE
  address.nl_groups |= RTMGRP_IPV4_RULE;
#endif
  if (bind(fd,(struct sockaddr *)&address,sizeof(address))) {
    close(fd);
    return -1;
  }
  return fd;
}
static pid_t sw_start_check(void) {
  ng_config config;
  int present;
  if (!ng_config_load(&config,&present) || !present || !config.managed ||
      config.selected != NG_WIFI || !config.link[NG_WIFI].enabled ||
      config.link[NG_ETHERNET].enabled || config.link[NG_WIFI].method != NG_STATIC ||
      !*config.link[NG_WIFI].ssid) return 0;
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
    char *args[] = {"control","--static-event",NULL};
    char *env[] = {"PATH=/usr/sbin:/usr/bin:/sbin:/bin",NULL};
    fexecve(helper,args,env);
    _exit(127);
  }
  close(helper);
  return child;
}
static void sw_tick(long long now) {
  static int fd = -2;
  static long long sample;
  static pid_t worker;
  static sw_schedule plan;
  if (now < sample) return;
  sample = now + 400;
  if (fd == -2) {
    fd = sw_subscribe();
    sw_notice(&plan,now);
    if (fd < 0) fprintf(stderr,"Static Wi-Fi event socket unavailable\n");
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
        break;
      }
      if (slen != sizeof(sender) || sender.nl_family!=AF_NETLINK || sender.nl_pid) continue;
      if ((size_t)n > sizeof(buf.data) ||
          sw_relevant(&buf.hdr,(unsigned int)n,if_nametoindex("wlan0")))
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
  worker = sw_start_check();
  if (worker < 0) sw_retry(&plan,now);
}
#else
static inline void sw_tick(long long now) { (void)now; }
#endif
#endif
