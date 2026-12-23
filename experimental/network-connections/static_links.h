/* SPDX-License-Identifier: GPL-3.0-or-later
 * Post-boot recovery under operation.lock and lease.lock. Rebuild only missing
 * policy for the selected static address. Never take over another address. */
#ifndef CC2_STATIC_LINKS_H
#define CC2_STATIC_LINKS_H

static inline const char *sl_table(int i) {
  return i == NG_WIFI ? NG_WIFI_TABLE : NG_ETH_TABLE;
}
static inline const char *sl_priority(int i) {
  return i == NG_WIFI ? NG_WIFI_PRIORITY : NG_ETH_PRIORITY;
}
static inline int sl_static(const ng_config *c) {
  return c->managed && ng_config_valid(c) &&
         c->link[c->selected].method == NG_STATIC &&
         (c->selected != NG_WIFI || c->link[NG_WIFI].ssid[0]);
}
static inline int sl_lease_matches(const ng_iface *p, const ng_lease *l) {
  return p->enabled && p->method == l->method &&
         (p->method == NG_DHCP || (p->prefix == l->prefix &&
          !strcmp(p->ip,l->ip) && !strcmp(p->gateway,l->gateway)));
}
static inline int sl_link(int i, const ng_iface *p, unsigned index) {
  if (!index || if_nametoindex(ng_name(i)) != index) return 0;
  if (i == NG_WIFI) return sw_associated(p);
  ng_usb_profile usb = ng_usb_observe();
  return usb.readable && ng_usb_allowed(&usb) && ng_usb_bound(&usb) &&
         ng_carrier(i);
}
static inline int sl_arp(int i) {
  const char *path = i == NG_WIFI ? "/proc/sys/net/ipv4/conf/wlan0/arp_ignore"
                                  : "/proc/sys/net/ipv4/conf/cc2lan0/arp_ignore";
  char v[8];
  size_t len;
  return ng_read_file(path,v,sizeof(v),&len,0) && len == 2 && !strcmp(v,"1\n") &&
         ng_read_file("/proc/sys/net/ipv4/conf/all/arp_ignore",v,sizeof(v),&len,0)
         && len == 2 && (!strcmp(v,"0\n") || !strcmp(v,"1\n"));
}

/* peer is nonempty only for a distinct, configured, live /32 backed by a
 * verified lease for this boot. A stale lease alone never grants ownership. */
static inline int sl_addresses(const ng_config *c, char peer[16]) {
  int i = c->selected, j = 1-i, count = 0;
  const char *want = c->link[i].ip;
  ng_lease other;
  struct ifaddrs *list = NULL;
  peer[0] = 0;
  if (getifaddrs(&list)) return SW_RETRY;
  for (struct ifaddrs *a=list; a; a=a->ifa_next) {
    if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET) continue;
    char ip[16];
    if (!a->ifa_name || !inet_ntop(AF_INET,
        &((struct sockaddr_in *)a->ifa_addr)->sin_addr,ip,sizeof(ip))) goto conflict;
    int primary = !strcmp(a->ifa_name,ng_name(i));
    if (!primary && !strcmp(ip,want)) goto conflict;
    if (!primary && strcmp(a->ifa_name,ng_name(j))) continue;
    if (!a->ifa_netmask || a->ifa_netmask->sa_family != AF_INET ||
        ((struct sockaddr_in *)a->ifa_netmask)->sin_addr.s_addr != UINT32_MAX)
      goto conflict;
    if (primary) {
      if (++count != 1 || strcmp(ip,want)) goto conflict;
    } else {
      if (*peer) goto conflict;
      strcpy(peer,ip);
    }
  }
  freeifaddrs(list);
  if (!*peer && !c->link[j].enabled) return count;
  if (!*peer && i == NG_WIFI && !if_nametoindex(ng_name(j)))
    return ng_static_wifi_alone(c) ? count : SW_CONFLICT;
  if (!ng_lease_load(j,&other)) {
    struct stat st;
    const char *path = j == NG_WIFI ? NG_RUN "/wifi.lease" : NG_RUN "/ethernet.lease";
    return !*peer && lstat(path,&st) && errno == ENOENT ? count : SW_CONFLICT;
  }
  if (other.present != !!*peer || (*peer && (strcmp(other.ip,peer) ||
      !sl_lease_matches(&c->link[j],&other)))) return SW_CONFLICT;
  return count;
conflict:
  freeifaddrs(list);
  return SW_CONFLICT;
}

static inline int sl_rules(char *text, int i, const char *ip,
                           const char *address, const char *peer) {
  int bits = 0, peer_seen = 0, local = 0;
  while (*text) {
    char *end = strchr(text,'\n'), *v[16];
    if (!end) return SW_CONFLICT;
    *end = 0;
    int n = sw_words(text,v);
    text = end+1;
    if (n <= 0 || !strcmp(v[0],"22059:")) return SW_CONFLICT;
    if (!strcmp(v[0],"0:") || (local == -1 && !strcmp(v[0],"1:"))) {
      if (n != 5 || strcmp(v[1],"from") || strcmp(v[2],"all") ||
          strcmp(v[3],"lookup")) return SW_CONFLICT;
      /* Some builds put prelocal at 0 and local at 1. */
      if (!strcmp(v[0],"0:") && !local && !strcmp(v[4],"prelocal")) {
        local = -1;
        continue;
      }
      if (local == 1 || (local == -1 && strcmp(v[0],"1:")) ||
          (strcmp(v[4],"local") && strcmp(v[4],"255"))) return SW_CONFLICT;
      local = 1;
      continue;
    }
    int all = !strcmp(v[0],NG_SELECTED_PRIORITY ":");
    int target = !strcmp(v[0],NG_WIFI_PRIORITY ":") ? NG_WIFI :
                 !strcmp(v[0],NG_ETH_PRIORITY ":") ? NG_ETHERNET : -1;
    if (all) target = i;
    if (target < 0) continue;
    if (n != 5 || strcmp(v[1],"from") || strcmp(v[3],"lookup") ||
        strcmp(v[4],sl_table(target))) return SW_CONFLICT;
    if (target != i) {
      char other[24];
      snprintf(other,sizeof(other),"%s/32",peer);
      if (!*peer || peer_seen++ || (strcmp(v[2],peer) && strcmp(v[2],other)))
        return SW_CONFLICT;
      continue;
    }
    int flag = all ? SW_ALL : SW_SOURCE;
    if ((bits & flag) || (all ? strcmp(v[2],"all") :
        (strcmp(v[2],ip) && strcmp(v[2],address)))) return SW_CONFLICT;
    bits |= flag;
  }
  return local == 1 && peer_seen == !!*peer ? bits : SW_CONFLICT;
}

static inline int sl_snapshot(const ng_config *c, unsigned index, const char *subnet,
                              const char *address, int *assigned) {
  int i = c->selected;
  const ng_iface *p = &c->link[i];
  char data[8192], owner[4], peer[16];
  size_t used;
  if (!ng_read_file(NG_RUN "/routing.owned",owner,sizeof(owner),&used,1) ||
      used != 2 || strcmp(owner,"1\n")) return SW_CONFLICT;
  if (!sl_link(i,p,index)) return SW_RETRY;
  if (!sl_arp(i)) return SW_CONFLICT;
  *assigned = sl_addresses(c,peer);
  if (*assigned < 0) return *assigned;
  if (!ng_command("ip",data,sizeof(data),2,"-4","rule","show",NULL) ||
      !*data || strlen(data) >= sizeof(data)-1) return SW_RETRY;
  int rules = sl_rules(data,i,p->ip,address,peer);
  if (rules < 0) return rules;
  if (!ng_command("ip",data,sizeof(data),2,"-4","route","show","table",
                  sl_table(i),NULL) || strlen(data) >= sizeof(data)-1) return SW_RETRY;
  int routes = sw_parse_dev(data,0,p,subnet,address,ng_name(i));
  return routes < 0 ? routes : routes | rules;
}

static inline int sl_reconcile(const ng_config *c) {
  if (!sl_static(c)) return SW_CONFLICT;
  int i = c->selected;
  const ng_iface *p = &c->link[i];
  const char *dev = ng_name(i), *table = sl_table(i);
  unsigned index = if_nametoindex(dev);
  ng_lease lease;
  if (!index || !ng_lease_load(i,&lease) || !lease.present) return SW_RETRY;
  if (!sl_lease_matches(p,&lease)) return SW_CONFLICT;
  char subnet[32], address[24];
  ng_subnet(subnet,p->ip,p->prefix);
  snprintf(address,sizeof(address),"%s/32",p->ip);
  if (!*subnet) return SW_CONFLICT;
  /* At most one addition per observation. Stop on any lost or unconfirmed
   * entry. A failed read is never equivalent to an empty table. */
  enum { IP = 16, FULL = SW_EXACT | IP };
  int required = 0, empty = 0;
  for (int step=0; step<7; ++step) {
    int assigned = 0;
    int have = sl_snapshot(c,index,subnet,address,&assigned);
    if (have < 0) return have;
    if (assigned) have |= IP;
    if ((have & required) != required) return SW_RETRY;
    if (have == FULL) {
      if (required) ng_event(i == NG_WIFI ? "static_wifi_recovered" :
                                             "static_lan_recovered");
      return !!required;
    }
    if (!assigned && !empty) {
      empty = 1;
      poll(NULL,0,200);
      continue;
    }
    if (!sl_link(i,p,index)) return SW_RETRY;
    if (!required) {
      /* Record the verified missing bits BEFORE attempting an addition.
       * No address, MAC, SSID or credentials are recorded. */
      char message[64];
      snprintf(message,sizeof(message),"static_audit_%s_missing_%02x",
               i == NG_WIFI ? "wifi" : "lan", (unsigned)(FULL & ~have));
      ng_event(message);
    }
    int ok;
    if (!assigned) {
      ok = ng_command("ip",NULL,0,2,"-4","addr","add",address,"dev",dev,NULL);
      required = have | IP;
    } else if (!(have & SW_LINK)) {
      ok = ng_command("ip",NULL,0,2,"-4","route","add",subnet,"dev",dev,
                      "scope","link","src",p->ip,"table",table,NULL);
      required = have | SW_LINK;
    } else if (!(have & SW_GATE)) {
      ok = p->gateway[0] ?
        ng_command("ip",NULL,0,2,"-4","route","add","default","via",p->gateway,
                   "dev",dev,"src",p->ip,"table",table,NULL) :
        ng_command("ip",NULL,0,2,"-4","route","add","unreachable","default",
                   "table",table,NULL);
      required = have | SW_GATE;
    } else if (!(have & SW_SOURCE)) {
      ok = ng_rule_add(sl_priority(i),address,table);
      required = have | SW_SOURCE;
    } else {
      ok = ng_rule_add(NG_SELECTED_PRIORITY,"all",table);
      required = have | SW_ALL;
    }
    if (!ok) return SW_RETRY;
  }
  return SW_RETRY;
}
#endif
