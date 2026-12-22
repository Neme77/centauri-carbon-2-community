#ifndef CC2_CONNECTIONS_BOOT_H
#define CC2_CONNECTIONS_BOOT_H
#include "profile-pins.h"
/* Included after the transaction functions. No long-lived manager daemon. */
/* The request loads startup delegates only. The saved network configuration
 * and the usual Ethernet confirmation transaction stay independent. */
static inline int ng_exhaust_boot_requested(const char *floor_enabled) {
  char requested[40], boot[40];
  size_t size;
  return ng_boot_id(boot) &&
         ng_read_file(NG_STATE "/exhaust-network-boot", requested,
                      sizeof(requested), &size, 1) &&
         size == 36 && memcmp(requested, boot, 36) &&
         (!floor_enabled || !access(floor_enabled, F_OK));
}
static inline int ng_wifi_compatible(void) {
  char sha[65];
  return ng_hash_file("/bin/wifi_daemon", sha) &&
         !strcmp(sha, "8e19a620921c6f4f21bde910cc3d960af5400d223493041eb96f1e92"
                      "1dcbe3c1") &&
         ng_hash_file("/etc/init.d/printer", sha) &&
         !strcmp(sha, NG_PRINTER_INIT_SHA);
}
static inline int ng_mark_qualified(void) {
  char boot[40];
  return ng_boot_id(boot) && ng_atomic(NG_RUN, "qualified", boot, 36);
}
static inline int ng_qualified_this_boot(void) {
  char boot[40], saved[40];
  size_t n;
  return ng_boot_id(boot) &&
         ng_read_file(NG_RUN "/qualified", saved, sizeof(saved), &n, 1) &&
         n == 36 && !memcmp(boot, saved, 36) && ng_wifi_compatible();
}
static inline int ng_managed(void) {
  ng_config c;
  return ng_qualified_this_boot() && ng_effective_config(&c) && c.managed;
}
static inline int ng_raw_runtime_markers(void) {
  const char *roles[] = {"camera", "printer"},
             *names[] = {"ai_camera", "elegoo_printer"};
  for (int role = 0; role < 2; role++) {
    DIR *d = opendir("/proc");
    if (!d)
      return 0;
    struct dirent *e;
    long pid = 0;
    int count = 0;
    while ((e = readdir(d))) {
      char *end;
      long n = strtol(e->d_name, &end, 10);
      if (!*e->d_name || *end || n <= 1)
        continue;
      char path[128], comm[64];
      size_t size;
      snprintf(path, sizeof(path), "/proc/%ld/comm", n);
      if (ng_read_file(path, comm, sizeof(comm), &size, 0)) {
        comm[strcspn(comm, "\n")] = 0;
        if (!strcmp(comm, names[role])) {
          pid = n;
          count++;
        }
      }
    }
    closedir(d);
    if (count != 1)
      return 0;
    char path[256], marker[512], expected[128];
    size_t size;
    snprintf(path, sizeof(path), "/tmp/cc2-network-compat-r1.%s.status",
             roles[role]);
    snprintf(expected, sizeof(expected), "pid=%ld role=%s patched=1", pid,
             roles[role]);
    if (!ng_read_file(path, marker, sizeof(marker), &size, 0) ||
        !strstr(marker, expected))
      return 0;
  }
  return 1;
}
static inline int ng_wpa_available(void) {
  char reply[64];
  return ng_wpa("PING", reply, sizeof(reply), 250) && !strcmp(reply, "PONG\n");
}
static inline int ng_legacy_restore(void) {
  /* Never leave the old unconditional timer running behind a permanent owner.
   * This is read-only: finish the old session before installing this manager.
   */
  if (access("/tmp/cc2-network-compat-r1/active", F_OK))
    return errno == ENOENT;
  char digest[65];
  if (!ng_hash_file("/tmp/cc2-network-compat-r1/manage.sh", digest) ||
      strcmp(
          digest,
          "5f548f24b150eda793a2e7c712a8e6f7a601f2238517b591660ed2df753df0c4"))
    return 0;
  char active[256];
  size_t size;
  if (!ng_read_file("/tmp/cc2-network-compat-r1/active", active, sizeof(active),
                    &size, 1))
    return 0;
  active[strcspn(active, "\n")] = 0;
  const char *prefix = "/tmp/cc2-network-compat-r1/state.";
  if (strncmp(active, prefix, strlen(prefix)) ||
      strchr(active + strlen(prefix), '/'))
    return 0;
  char marker[512];
  snprintf(marker, sizeof(marker), "%s/restored", active);
  return !access(marker, F_OK);
}
static inline int ng_adopt_legacy_rule(void) {
  char rules[8192];
  if (!ng_command("ip", rules, sizeof(rules), 2, "-4", "rule", "show", NULL))
    return 0;
  int found = 0;
  for (char *p = rules; *p;) {
    char *end = strchr(p, '\n');
    if (end)
      *end = 0;
    if (!strncmp(p, "22040:", 6))
      return 0;
    if (!strncmp(p, "22030:", 6)) {
      int priority, table;
      char source[40], extra;
      if (sscanf(p, "%d: from %39s lookup %d %c", &priority, source, &table,
                 &extra) != 3 ||
          table != 200 ||
          (strcmp(source, "192.168.1.107") &&
           strcmp(source, "192.168.1.107/32")))
        return 0;
      found++;
    }
    if (!end)
      break;
    p = end + 1;
  }
  if (!found)
    return 1;
  if (found != 1)
    return 0;
  char ip[16];
  if (!ng_live_ip(NG_ETHERNET, ip) || strcmp(ip, "192.168.1.107"))
    return 0;
  /* The rule is removed only after new source routing is usable. Leave table
   * 200 untouched: an inactive legacy table cannot affect other routing owners.
   */
  if (ng_rule_present(NG_ETH_PRIORITY, "192.168.1.107/32", NG_ETH_TABLE) != 1)
    return 0;
  return ng_command("ip", NULL, 0, 2, "-4", "rule", "del", "priority", "22030",
                    "from", "192.168.1.107/32", "table", "200", NULL);
}
static inline int ng_seed_installation(void) {
  if (!ng_directory(NG_STATE) || !ng_directory(NG_RUN) ||
      !ng_check_profile("wifi"))
    return 0;
  ng_config c;
  int configured;
  if (!ng_config_load(&c, &configured))
    return 0;
  if (configured)
    return 1;
  if (!ng_legacy_restore())
    return 0;
  ng_defaults(&c);
  ng_seed_wifi();
  return ng_blob_write(NG_STATE, "config.bin", &c, sizeof(c));
}
static inline int ng_wait_camera_link(void) {
  ng_config c;
  if (!ng_effective_config(&c) || !c.managed || !c.ethernet_support ||
      !c.link[NG_ETHERNET].enabled)
    return 1;
  if (ng_defer_secondary_lan(&c)) {
    ng_event("camera_wifi_usb_absent");
    return 1;
  }
  long long deadline = ng_now() + 35000;
  while (!ng_carrier(NG_ETHERNET) && ng_now() < deadline)
    poll(NULL, 0, 250);
  int ready = ng_carrier(NG_ETHERNET);
  ng_event(ready ? "camera_ethernet_carrier_ready"
                 : "camera_ethernet_carrier_timeout");
  return ready;
}
#include "static_wifi.h"
#include "static_links.h"
/* Called only for a managed Wi-Fi profile. Do not assign a static IP to a
 * different network that deliberately fell back to automatic configuration. */
static inline int sw_boot_confirm(const ng_config *c, const char *boot) {
  if (!sw_selected(c)) return 1;
  int leases = ng_lock("lease.lock", 1);
  int result = SW_RETRY;
  if (leases >= 0) {
    ng_lease l;
    char actual[33];
    if (ng_lease_load(NG_WIFI,&l) && l.present && l.method == NG_DHCP &&
        ng_wifi_connected(-1) && ng_wifi_ssid(actual) &&
        strcmp(actual,c->link[NG_WIFI].ssid)) {
      close(leases);
      return 1;
    }
    result = sw_reconcile(c,1);
    close(leases);
  }
  if (result >= 0) return 1;
  ng_atomic(NG_RUN,"static.pending",boot,36);
  ng_event(result == SW_CONFLICT ? "static_wifi_profile_conflict" :
                                  "static_wifi_routes_unconfirmed");
  return 0;
}
/* Exit 75 requests a bounded delayed observation by the panel. Never
 * acknowledge a boot which did not complete the original configuration. */
static inline int sw_late_check(int audit) {
  int op = ng_lock("operation.lock",0);
  if (op < 0) return 75;
  int code = 0, exists = 0, configured = 0;
  ng_config saved, live;
  ng_journal j;
  char boot[40], marker[40];
  size_t used;
  if (!ng_read_journal_required(&j,&exists) || (exists && j.phase != NG_IDLE) ||
      !ng_config_load(&saved,&configured) || !configured || !sl_static(&saved) ||
      !ng_effective_config(&live) || !sl_static(&live) ||
      saved.selected != live.selected ||
      saved.ethernet_support != live.ethernet_support ||
      memcmp(saved.link,live.link,sizeof(saved.link))) {
    if (audit) ng_event("static_audit_skipped");
    goto done;
  }
  code = 75;
  if (!ng_boot_id(boot) || !ng_qualified_this_boot()) goto done;
  int complete = ng_read_file(NG_RUN "/boot.complete",marker,sizeof(marker),&used,1) &&
                 used == 36 && !memcmp(marker,boot,36);
  if (!complete && !(ng_read_file(NG_RUN "/static.pending",marker,sizeof(marker),&used,1) &&
                     used == 36 && !memcmp(marker,boot,36))) goto done;
  int lease = ng_lock("lease.lock",0);
  if (lease < 0) goto done;
  /* Never complete a pending boot using the expanded policy. */
  int checked = complete ? sl_reconcile(&live) :
                sw_selected(&live) ? sw_reconcile(&live,1) : SW_CONFLICT;
  close(lease);
  if (checked >= 0) {
    if (!complete) {
      if (!ng_atomic(NG_RUN,"boot.complete",boot,36)) goto done;
      ng_event("boot_static_wifi_confirmed_late");
    }
    if (audit) ng_event(checked ? "static_audit_repaired" :
                                   "static_audit_verified");
    code = 0;
  } else if (checked == SW_CONFLICT) {
    code = 1;
  }
done:
  close(op);
  return code;
}
/* Never compete with S23 for operation.lock before its first configuration.
 * The manager will check the same boot ID again under both ownership checks. */
static inline int sw_boot_observed(void) {
  char boot[40], marker[40];
  size_t used;
  if (!ng_boot_id(boot)) return 0;
  if (ng_read_file(NG_RUN "/boot.complete",marker,sizeof(marker),&used,1) &&
      used == 36 && !memcmp(marker,boot,36)) return 1;
  return ng_read_file(NG_RUN "/static.pending",marker,sizeof(marker),&used,1) &&
         used == 36 && !memcmp(marker,boot,36);
}
/* Native udhcpc can deliver a lease while S23 validates a static profile.
 * Wait only inside this early callback. Never take a lock needed by S23,
 * start a client, write an address or claim an unqualified connection. */
static inline int sw_native_wifi_lease(void) {
  ng_config saved;
  ng_journal j;
  int configured, exists;
  char boot[40], reply[4096], state[32], escaped[129], ssid[33];
  struct stat st;
  long long start = ng_now();
  if (start < 0 || start >= 120000 ||
      !ng_config_load(&saved, &configured) || !configured ||
      !sw_selected(&saved))
    return 0; /* The original native decision stands for automatic DHCP. */
  if (!ng_boot_id(boot) || sw_boot_observed() ||
      !ng_read_journal_required(&j, &exists) || (exists && j.phase != NG_IDLE) ||
      !lstat(NG_RUN "/boot-config.bin", &st) || errno != ENOENT)
    return ng_managed();
  /* One STATUS reply binds both the association and the exact saved SSID. */
  if (!ng_wpa("STATUS", reply, sizeof(reply), 500) ||
      !ng_wpa_field(reply, "wpa_state", state, sizeof(state)) ||
      strcmp(state, "COMPLETED") ||
      !ng_wpa_field(reply, "ssid", escaped, sizeof(escaped)) ||
      !ng_wifi_unescape(escaped, ssid) || strcmp(ssid, saved.link[NG_WIFI].ssid))
    return ng_managed();
  /* The marker is only a wakeup. The normal owner check is authoritative. */
  for (int i = 0; i < 80; ++i) {
    char marker[40];
    size_t n;
    if (ng_read_file(NG_RUN "/qualified", marker, sizeof(marker), &n, 1) &&
        n == 36 && !memcmp(marker, boot, 36))
      break;
    long long now = ng_now();
    if (now < start || now - start >= 8000 || poll(NULL, 0, 100) < 0)
      break;
  }
  int owned = ng_managed();
  ng_event(owned ? "static_wifi_native_lease_suppressed" :
                   "static_wifi_native_lease_fallback");
  return owned;
}
/* R4.21. Do not start a second owner. S23 alone verifies the profile,
 * takes operation.lock, marks qualified and configures the interface.
 * Exit 0 = existing managed path, 1 = native path, 10 = async decision. */
#define SW_REQUEST "wifi-start.request"
static inline int sw_boot_static(const ng_config *c) {
  return sw_selected(c) && (!c->ethernet_support || ng_boot_absent_lan(c));
}
static inline int sw_early_profile(ng_config *c) {
  int configured, exists;
  ng_journal j;
  char boot[40];
  struct stat st;
  long long now = ng_now();
  return now >= 0 && now < 120000 &&
         ng_config_load(c,&configured) && configured && c->managed &&
         c->selected == NG_WIFI && c->link[NG_WIFI].enabled &&
         c->link[NG_WIFI].method == NG_STATIC && c->link[NG_WIFI].ssid[0] &&
         ng_boot_id(boot) && !sw_boot_observed() &&
         ng_read_journal_required(&j,&exists) && (!exists || j.phase == NG_IDLE) &&
         lstat(NG_RUN "/boot-config.bin",&st) < 0 && errno == ENOENT;
}
static inline int sw_request_valid(const char *id) {
  size_t len = strlen(id);
  return len && len <= 10 && strspn(id,"0123456789") == len;
}
static inline int sw_current_request(const char *id) {
  char b[16];
  size_t n;
  return ng_read_file(NG_RUN "/" SW_REQUEST,b,sizeof(b),&n,1) &&
         n == strlen(id) && !memcmp(id,b,n);
}
static inline int sw_wifi_entry(const char *op, const char *id) {
  int start = !strcmp(op,"start") || !strcmp(op,"boot") ||
              !strcmp(op,"restart") || !strcmp(op,"reload");
  if (start || !strcmp(op,"stop")) {
    /* Cancel an old wait even if the new operation uses native DHCP. */
    if (unlink(NG_RUN "/" SW_REQUEST) < 0 && errno != ENOENT)
      return ng_managed() ? 0 : 1;
  }
  if (ng_managed()) return 0;
  ng_config c;
  if (!start || !sw_request_valid(id) || !sw_early_profile(&c) ||
      !ng_atomic(NG_RUN,SW_REQUEST,id,strlen(id)))
    return ng_managed() ? 0 : 1;
  return 10;
}
/* Only called by the background subshell. A single STATUS response must
 * bind the completed association and the exact decoded SSID. */
static inline int sw_association(const ng_config *c) {
  char reply[4096], state[32], escaped[129], ssid[33];
  if (!ng_wpa("STATUS",reply,sizeof(reply),150) ||
      !ng_wpa_field(reply,"wpa_state",state,sizeof(state)) ||
      strcmp(state,"COMPLETED") ||
      !ng_wpa_field(reply,"ssid",escaped,sizeof(escaped)) ||
      !ng_wifi_unescape(escaped,ssid)) return -1;
  return !strcmp(ssid,c->link[NG_WIFI].ssid);
}
static inline int sw_wait_wifi(const char *id) {
  ng_config c;
  if (!sw_request_valid(id) || !sw_current_request(id)) return 0;
  if (ng_managed()) {
    ng_event("static_wifi_pre_dhcp_owned");
    return 0;
  }
  long long start = ng_now();
  if (start < 0 || !sw_early_profile(&c) || !sw_boot_static(&c)) return 1;
  ng_event("static_wifi_pre_dhcp_wait");
  int matched = 0;
  for (int i = 0; i < 50; i++) {
    long long now = ng_now();
    if (now < start || now - start >= 5000) break;
    if (!sw_current_request(id)) return 0;
    if (ng_managed()) {
      ng_event("static_wifi_pre_dhcp_owned");
      return 0;
    }
    if (!matched || i % 5 == 0) {
      int same = sw_association(&c);
      if (!same || (same < 0 && (matched || i >= 1))) {
        ng_event(same ? "static_wifi_pre_dhcp_no_status" :
                        "static_wifi_pre_dhcp_other_network");
        break;
      }
      matched = same > 0;
    }
    if (poll(NULL,0,100) < 0 && errno != EINTR) break;
  }
  if (!sw_current_request(id) || ng_managed()) return 0;
  ng_event("static_wifi_pre_dhcp_native_fallback");
  return 1;
}
/* Only on failure to apply the static boot profile, never on a link
 * notification, missing peer, incomplete audit or pending route check.
 * The caller stores this copy in NG_RUN only, leaving config.bin intact. */
static inline int sw_boot_dhcp_fallback(ng_config *c) {
  if (!sw_boot_static(c)) return 0;
  memset(&c->link[NG_WIFI],0,sizeof(c->link[NG_WIFI]));
  c->link[NG_WIFI].enabled = 1;
  c->link[NG_WIFI].method = NG_DHCP;
  return 1;
}
static inline int ng_boot_run(void) {
  if (!ng_directory(NG_RUN) || !ng_directory(NG_STATE))
    return 0;
  int lock = ng_lock("operation.lock", 0);
  if (lock < 0)
    return 1;
  char boot[40];
  int ok = 0;
  if (!ng_boot_id(boot))
    goto finish;
  char finished[40];
  size_t finished_size;
  if (ng_read_file(NG_RUN "/boot.complete",finished,sizeof(finished),&finished_size,1) &&
      finished_size == 36 && !memcmp(finished,boot,36)) {
    ng_event("boot_duplicate_worker_skipped");
    close(lock);
    return 1;
  }
  ng_event("boot_worker_started");
  ng_journal j;
  int exists;
  if (!ng_read_journal_required(&j, &exists))
    goto finish;
  if (exists && ng_phase_active(&j)) {
    if (!strcmp(j.boot, boot) && ng_ready_watch(&j)) {
      ok = 1;
      goto finish;
    }
    long long wait = ng_now() + 45000;
    while (!ng_wpa_available() && ng_now() < wait)
      poll(NULL, 0, 250);
    if (!ng_wpa_available()) {
      ng_event("boot_native_wifi_unavailable");
      goto finish;
    }
    ok = ng_restore(&j, "interrupted_restart", 1);
    if (!ok)
      goto finish;
  }
  ng_config config;
  int configured;
  if (!ng_config_load(&config, &configured))
    goto finish;
  if (!configured || !config.managed) {
    ok = 1;
    goto finish;
  }
  ng_event("boot_profile_check_started");
  if (!ng_check_profile(config.ethernet_support ? "boot" : "wifi")) {
    ng_event("boot_profile_unsupported");
    goto finish;
  }
  ng_event("boot_profile_check_ready");
  /* CC2_R420_WIFI_FIRST */
  int wifi_first = config.ethernet_support && ng_boot_absent_lan(&config) &&
                   ng_atomic(NG_RUN,"wifi-first",boot,36);
  if (wifi_first) ng_event("boot_wifi_first_usb_absent");
  if (config.ethernet_support && !wifi_first) {
    /* The camera may be waiting for carrier before publishing its marker.
     * Bring up the qualified link first; addresses and routes still follow
     * native service verification. */
    if (config.link[NG_ETHERNET].enabled &&
        !ng_defer_secondary_lan(&config) &&
        (!ng_load_drivers() ||
         !ng_sysctl_iface(NG_ETHERNET, "ipv6", "disable_ipv6", "1\n") ||
         !ng_command("ip", NULL, 0, 2, "link", "set", "dev",
                     ng_name(NG_ETHERNET), "up", NULL)))
      ng_event("boot_ethernet_link_preparation_failed");
    ng_event("boot_wait_native_services");
    long long wait = ng_now() + 80000;
    while (!ng_raw_runtime_markers() && ng_now() < wait)
      poll(NULL, 0, 500);
    if (!ng_raw_runtime_markers() || !ng_runtime_ready()) {
      ng_event("boot_native_compatibility_unavailable");
      goto wifi_recovery;
    }
  }
  ng_event(wifi_first ? "boot_lan_check_deferred" : "boot_native_services_ready");
  if (!ng_mark_qualified())
    goto finish;
  {
    long long wait = ng_now() + 45000;
    while (!ng_wpa_available() && ng_now() < wait)
      poll(NULL, 0, 250);
  }
  ng_event("boot_apply_saved_connection");
  if (ng_apply_config(&config, NULL, 0, 1)) {
    if (!sw_boot_confirm(&config,boot)) goto finish;
    ng_event("boot_connection_ready");
    ok = 1;
    goto finish;
  }
wifi_recovery:
  if (sw_boot_dhcp_fallback(&config)) ng_event("static_wifi_boot_dhcp_override");
  /* Startup recovery preserves the saved preference but does not switch back
   * later when signal quality or cable state changes. Commuta remains manual.
   */
  config.selected = NG_WIFI;
  config.link[NG_WIFI].enabled = 1;
  config.link[NG_ETHERNET].enabled = 0;
  config.managed = 1;
  if (!ng_blob_write(NG_RUN, "boot-config.bin", &config, sizeof(config)) ||
      !ng_mark_qualified())
    goto finish;
  ok = ng_apply_config(&config, NULL, 0, 1) && sw_boot_confirm(&config,boot);
  ng_event(ok ? "boot_wifi_recovery" : "boot_recovery_incomplete");
finish:
  if (ok)
    ng_atomic(NG_RUN, "boot.complete", boot, 36);
  close(lock);
  return ok;
}
static inline int ng_ensure_boot(void) {
  ng_config c;
  int configured;
  if (!ng_config_load(&c, &configured))
    return 0;
  ng_journal j;
  int exists;
  if (!ng_read_journal_required(&j, &exists))
    return 0;
  if ((!configured || !c.managed) && !(exists && ng_phase_active(&j)))
    return 1;
  if (!ng_directory(NG_RUN))
    return 0;
  if (exists && ng_phase_active(&j)) {
    char boot[40];
    if (ng_boot_id(boot) && !strcmp(boot, j.boot) && ng_ready_watch(&j))
      return 1;
  }
  char boot[40], done[40];
  size_t n;
  if (ng_boot_id(boot) &&
      ng_read_file(NG_RUN "/boot.complete", done, sizeof(done), &n, 1) &&
      n == 36 && !memcmp(boot, done, 36))
    return 1;
  pid_t pid = fork();
  if (pid < 0)
    return 0;
  if (!pid) {
    if (setsid() < 0)
      _exit(126);
    signal(SIGHUP, SIG_IGN);
    int null = open("/dev/null", O_RDWR);
    if (null < 0 || dup2(null, 0) < 0 || dup2(null, 1) < 0 || dup2(null, 2) < 0)
      _exit(126);
    long max = sysconf(_SC_OPEN_MAX);
    if (max < 0 || max > 65536)
      max = 65536;
    for (int i = 3; i < max; i++)
      close(i);
    char *args[] = {"control", "--boot", NULL};
    char *env[] = {"PATH=/usr/sbin:/usr/bin:/sbin:/bin", NULL};
    execve(NG_COMPONENT "/control", args, env);
    _exit(127);
  }
  return 1;
}
#endif
