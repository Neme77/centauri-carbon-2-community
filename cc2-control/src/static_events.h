/* SPDX-License-Identifier: GPL-3.0-or-later
 * A neighbour failure is a hint, never permission to evict a cache entry. */
#ifndef CC2_STATIC_EVENTS_H
#define CC2_STATIC_EVENTS_H
#include <linux/neighbour.h>

static inline int sl_match(unsigned index, unsigned wifi, unsigned lan) {
  return index && (index == wifi || index == lan);
}

/* Fold a whole datagram. An ARP storm must not mask a later route deletion.
 * Only accept kernel senders (checked in sw_tick before this function). */
static inline int sl_relevant(struct nlmsghdr *h, unsigned bytes, unsigned wifi,
                              unsigned lan, long long now, long long *arp_due) {
  int failed = 0;
  while (NLMSG_OK(h,bytes)) {
    if (h->nlmsg_type == NLMSG_OVERRUN) return 1;
    if ((h->nlmsg_type == RTM_NEWADDR || h->nlmsg_type == RTM_DELADDR) &&
        h->nlmsg_len >= NLMSG_LENGTH(sizeof(struct ifaddrmsg))) {
      struct ifaddrmsg *a = NLMSG_DATA(h);
      if (a->ifa_family == AF_INET && sl_match(a->ifa_index,wifi,lan)) return 1;
    }
    if (h->nlmsg_type == RTM_NEWLINK &&
        h->nlmsg_len >= NLMSG_LENGTH(sizeof(struct ifinfomsg))) {
      struct ifinfomsg *l = NLMSG_DATA(h);
      if (sl_match(l->ifi_index,wifi,lan) && (l->ifi_flags & IFF_RUNNING))
        return 1;
    }
    if (h->nlmsg_type == RTM_NEWNEIGH &&
        h->nlmsg_len >= NLMSG_LENGTH(sizeof(struct ndmsg))) {
      struct ndmsg *n = NLMSG_DATA(h);
      if (n->ndm_family == AF_INET && n->ndm_state == NUD_FAILED &&
          sl_match(n->ndm_ifindex,wifi,lan)) failed = 1;
    }
    if (h->nlmsg_type == RTM_DELROUTE &&
        h->nlmsg_len >= NLMSG_LENGTH(sizeof(struct rtmsg))) {
      struct rtmsg *r = NLMSG_DATA(h);
      if (r->rtm_family == AF_INET &&
          (r->rtm_table == 201 || r->rtm_table == 202)) return 1;
    }
    if (h->nlmsg_type == RTM_DELRULE) return 1;
    if (NLMSG_ALIGN(h->nlmsg_len) > bytes) break;
    h = NLMSG_NEXT(h,bytes);
  }
  if (!failed || now < *arp_due) return 0;
  *arp_due = now + 60000;
  return 1;
}
#endif
