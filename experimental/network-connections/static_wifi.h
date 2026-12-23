/* Single-interface managed Wi-Fi. The caller owns operation.lock and lease.lock.
 * Never infer a live route from a successful deferred ng_configure_routes(). */
#ifndef CC2_STATIC_WIFI_H
#define CC2_STATIC_WIFI_H
enum {
  SW_LINK = 1, SW_GATE = 2, SW_SOURCE = 4, SW_ALL = 8, SW_EXACT = 15,
  SW_CONFLICT = -1, SW_RETRY = -2
};
static inline int sw_selected(const ng_config *c) {
  return c->managed && c->selected == NG_WIFI &&
         c->link[NG_WIFI].enabled && c->link[NG_WIFI].method == NG_STATIC &&
         c->link[NG_WIFI].ssid[0] && ng_static_wifi_alone(c);
}
/* Read only the managed priorities and table. Unexpected ownership, duplicate
 * entries, a staged selection or extra selectors prohibit all repairs. */
static inline int sw_words(char *p, char **words) {
  int n = 0;
  while (*p) {
    if (*p == ' ' || *p == '\t') { ++p; continue; }
    if (n == 16) return -1;
    words[n++] = p;
    while (*p && *p != ' ' && *p != '\t') ++p;
    if (*p) *p++ = 0;
  }
  return n;
}
static inline int sw_parse_dev(char *text, int rules, const ng_iface *w,
                           const char *subnet, const char *address, const char *dev) {
  int bits = 0;
  while (*text) {
    char *end = strchr(text, '\n'), *v[16];
    if (!end) return SW_CONFLICT;
    *end = 0;
    int n = sw_words(text, v);
    text = end + 1;
    if (n <= 0) return SW_CONFLICT;
    int flag = 0;
    if (rules) {
      if (!strcmp(v[0], "22059:") || !strcmp(v[0], "22050:"))
        return SW_CONFLICT;
      if (!strcmp(v[0], "22051:")) flag = SW_SOURCE;
      else if (!strcmp(v[0], "22060:")) flag = SW_ALL;
      else continue;
      if (n != 5 || strcmp(v[1], "from") || strcmp(v[3], "lookup") ||
          strcmp(v[4], NG_WIFI_TABLE)) return SW_CONFLICT;
      if (flag == SW_SOURCE ? (strcmp(v[2], w->ip) && strcmp(v[2], address))
                            : strcmp(v[2], "all")) return SW_CONFLICT;
    } else if (n == 7 && !strcmp(v[0], subnet) && !strcmp(v[1], "dev") &&
               !strcmp(v[2], dev) && !strcmp(v[3], "scope") &&
               !strcmp(v[4], "link") && !strcmp(v[5], "src") &&
               !strcmp(v[6], w->ip)) {
      flag = SW_LINK;
    } else if (w->gateway[0] && n == 7 && !strcmp(v[0], "default") &&
               !strcmp(v[1], "via") && !strcmp(v[2], w->gateway) &&
               !strcmp(v[3], "dev") && !strcmp(v[4], dev) &&
               !strcmp(v[5], "src") && !strcmp(v[6], w->ip)) {
      flag = SW_GATE;
    } else if (!w->gateway[0] && n == 2 && !strcmp(v[0], "unreachable") &&
               !strcmp(v[1], "default")) flag = SW_GATE;
    else return SW_CONFLICT;
    if (bits & flag) return SW_CONFLICT;
    bits |= flag;
  }
  return bits;
}
static inline int sw_parse(char *text, int rules, const ng_iface *w,
                           const char *subnet, const char *address) {
  return sw_parse_dev(text,rules,w,subnet,address,"wlan0");
}
static inline int sw_read(const ng_iface *w, const char *subnet, const char *address) {
  char data[8192], owner[4];
  size_t used;
  if (!ng_read_file(NG_RUN "/routing.owned", owner, sizeof(owner), &used, 1)
      || used != 2 || strcmp(owner, "1\n")) return SW_CONFLICT;
  if (!ng_command("ip", data, sizeof(data), 2, "-4","rule","show",NULL) ||
      !*data || strlen(data) >= sizeof(data)-1) return SW_RETRY;
  int rules = sw_parse(data, 1, w, subnet, address);
  if (rules < 0) return rules;
  if (!ng_command("ip",data,sizeof(data),2,"-4","route","show","table",
                  NG_WIFI_TABLE,NULL) || strlen(data) >= sizeof(data)-1)
    return SW_RETRY;
  int routes = sw_parse(data, 0, w, subnet, address);
  return routes < 0 ? routes : (routes | rules);
}
static inline int sw_associated(const ng_iface *w) {
  char name[33];
  return ng_wifi_connected(-1) && ng_wifi_ssid(name) && !strcmp(name, w->ssid);
}
static inline int sw_addr(const ng_iface *w) {
  struct ifaddrs *list = NULL;
  int count = 0;
  if (getifaddrs(&list)) return SW_RETRY;
  for (struct ifaddrs *p = list; p; p = p->ifa_next) {
    if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET ||
        !p->ifa_name || strcmp(p->ifa_name, "wlan0")) continue;
    char ip[16];
    struct sockaddr_in *v4 = (struct sockaddr_in *)p->ifa_addr;
    if (++count != 1 || !p->ifa_netmask ||
        ((struct sockaddr_in *)p->ifa_netmask)->sin_addr.s_addr != UINT32_MAX ||
        !inet_ntop(AF_INET, &v4->sin_addr, ip, sizeof(ip)) || strcmp(ip, w->ip)) {
      count = SW_CONFLICT;
      break;
    }
  }
  freeifaddrs(list);
  return count;
}
/* Add only missing entries. No flush, replace, scan, DHCP start, link toggle,
 * resolver change, or change of interface selection. */
static inline int sw_reconcile(const ng_config *c, int add_ip) {
  const ng_iface *w = &c->link[NG_WIFI];
  ng_lease lease;
  if (!sw_selected(c) || !ng_config_valid(c)) return SW_CONFLICT;
  if (!ng_lease_load(NG_WIFI,&lease) || !lease.present) return SW_RETRY;
  if (lease.method != NG_STATIC || lease.prefix != w->prefix ||
      strcmp(lease.ip,w->ip) || strcmp(lease.gateway,w->gateway)) return SW_CONFLICT;
  if (!sw_associated(w)) return SW_RETRY;
  char subnet[32], address[24];
  ng_subnet(subnet,w->ip,w->prefix);
  snprintf(address,sizeof(address),"%s/32",w->ip);
  if (!*subnet) return SW_CONFLICT;
  int have = sw_read(w,subnet,address);
  if (have < 0) return have;
  int addr = sw_addr(w);
  if (addr < 0) return addr;
  if (!addr) {
    if (!add_ip) return SW_RETRY;
    /* Require two empty observations and reconfirm association. */
    poll(NULL,0,200);
    if (!sw_associated(w) || sw_addr(w) != 0) return SW_RETRY;
    if (!ng_static_wifi_alone(c)) return SW_RETRY;
    if (!ng_command("ip",NULL,0,2,"-4","addr","add",address,"dev","wlan0",NULL) ||
        sw_addr(w) != 1) return SW_RETRY;
    have = sw_read(w,subnet,address);
    if (have < 0) return have;
  }
  if (addr && have == SW_EXACT) return 0;
  if (!sw_associated(w) || sw_addr(w) != 1) return SW_RETRY;
  if (!ng_static_wifi_alone(c)) return SW_RETRY;
  char detail[64];
  snprintf(detail,sizeof(detail),"static_wifi_%s_missing_%02x",
           add_ip ? "confirm" : "reconnect",(unsigned)(SW_EXACT & ~have));
  ng_event(detail);
  if (!(have & SW_LINK) &&
      !ng_command("ip",NULL,0,2,"-4","route","add",subnet,"dev","wlan0",
                  "scope","link","src",w->ip,"table",NG_WIFI_TABLE,NULL))
    return SW_RETRY;
  if (!(have & SW_GATE)) {
    int ok = w->gateway[0] ?
      ng_command("ip",NULL,0,2,"-4","route","add","default","via",w->gateway,
                 "dev","wlan0","src",w->ip,"table",NG_WIFI_TABLE,NULL) :
      ng_command("ip",NULL,0,2,"-4","route","add","unreachable","default",
                 "table",NG_WIFI_TABLE,NULL);
    if (!ok) return SW_RETRY;
  }
  if (!(have & SW_SOURCE) &&
      !ng_rule_add(NG_WIFI_PRIORITY,address,NG_WIFI_TABLE)) return SW_RETRY;
  if (!(have & SW_ALL) &&
      !ng_rule_add(NG_SELECTED_PRIORITY,"all",NG_WIFI_TABLE)) return SW_RETRY;
  int after = sw_read(w,subnet,address);
  if (after < 0) return after;
  if (after != SW_EXACT || sw_addr(w) != 1 || !sw_associated(w)) return SW_RETRY;
  ng_event(addr ? "static_wifi_missing_routes_restored" :
                  "static_wifi_missing_address_restored");
  return 1;
}
#endif
