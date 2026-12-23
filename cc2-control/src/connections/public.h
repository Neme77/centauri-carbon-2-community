#ifndef CC2_CONNECTIONS_PUBLIC_H
#define CC2_CONNECTIONS_PUBLIC_H
#include "state.h"
#include "usb_policy.h"
/* An active journal also covers the time when the worker has exited and
 * the user must confirm. Only the worker holds the operation lock. */
static inline int ng_public_operation_lock(void) {
  int fd = open(NG_RUN "/operation.lock", O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
  if (fd >= 0) {
    int held = 0;
    if (flock(fd, LOCK_SH | LOCK_NB))
      held = (errno == EWOULDBLOCK || errno == EAGAIN) ? 1 : -1;
    close(fd);
    return held;
  }
  return -1;
}
static inline int ng_public_active(void) {
  if (ng_public_operation_lock() > 0)
    return 1;
  ng_journal j;
  return ng_journal_load(&j) &&
         (j.phase == NG_APPLYING || j.phase == NG_PENDING ||
          j.phase == NG_SAVING || j.phase == NG_RESTORING);
}
static inline void ng_public_lease(FILE *out, int iface) {
  ng_lease l;
  int have = ng_lease_load(iface, &l) && l.present;
  ng_config config;
  int known = have && ng_effective_config(&config) && config.managed;
  fprintf(out, "{\"known\":%s,\"method\":\"%s\",\"prefix\":%d,\"gateway\":",
          known ? "true" : "false",
          known ? (l.method == NG_STATIC ? "static" : "dhcp") : "unknown",
          have ? l.prefix : 0);
  ng_json_quote(out, have ? l.gateway : "");
  fputs(",\"dns1\":", out);
  ng_json_quote(out, have ? l.dns1 : "");
  fputs(",\"dns2\":", out);
  ng_json_quote(out, have ? l.dns2 : "");
  fputc('}', out);
}
/* Only expose a hint. The native activation checks remain authoritative. */
static inline long ng_public_patch_pid(const char *role) {
  char path[96], line[256], prefix[128];
  size_t size;
  snprintf(path, sizeof(path), "/tmp/cc2-network-compat-r1.%s.status", role);
  if (!ng_read_file(path, line, sizeof(line), &size, 0) || size != strlen(line))
    return 0;
  static const char start[] = "trial=NETWORK_COMPAT_R1 pid=";
  if (strncmp(line, start, sizeof(start) - 1))
    return 0;
  long pid = strtol(line + sizeof(start) - 1, NULL, 10);
  if (pid <= 1 || pid > 4194304)
    return 0;
  snprintf(prefix, sizeof(prefix), "%s%ld role=%s patched=1 ", start, pid, role);
  return strncmp(line, prefix, strlen(prefix)) ? 0 : pid;
}

static inline const char *ng_public_preparation(const ng_journal *j) {
  char request[40], current[40];
  size_t n;
  if (j->phase != NG_IDLE || j->op != NG_SUPPORT ||
      !j->desired.ethernet_support || j->previous.ethernet_support ||
      strlen(j->boot) != 36 || !ng_boot_id(current) ||
      !ng_read_file(NG_STATE "/exhaust-network-boot", request, sizeof(request),
                    &n, 1) || n != 36 || memcmp(request, j->boot, 36))
    return "unknown";
  return memcmp(current, request, 36) ? "restarted" : "power_cycle";
}

static inline void ng_public_json(FILE *out, int installed, int ready, int busy,
                                  int last_exit) {
  ng_config saved, effective;
  ng_journal j;
  int configured = 0;
  int valid =
      ng_config_load(&saved, &configured) && ng_effective_config(&effective);
  if (!valid) {
    ng_defaults(&saved);
    effective = saved;
  }
  int have = ng_journal_load(&j),
      active = have && (j.phase == NG_APPLYING || j.phase == NG_PENDING ||
                        j.phase == NG_SAVING || j.phase == NG_RESTORING);
  struct stat journal_info;
  if (!have &&
      (!lstat(NG_STATE "/journal.bin", &journal_info) || errno != ENOENT))
    valid = 0;
  static const char *phases[] = {"idle",   "applying",  "pending",
                                 "saving", "restoring", "failed"};
  fprintf(
      out,
      "{\"schema\":1,\"installed\":%s,\"state_valid\":%s,\"configured\":%s,"
      "\"ready\":%s,\"busy\":%s,\"last_exit\":%d,\"phase\":\"%s\",\"config\":",
      installed ? "true" : "false", valid ? "true" : "false",
      configured ? "true" : "false",
      installed && valid && ready ? "true" : "false",
      busy || active || ng_public_active() ? "true" : "false", last_exit,
      have ? phases[j.phase] : "idle");
  ng_config_json(out, &effective);
  fputs(",\"saved\":", out);
  ng_config_json(out, &saved);
  fputs(",\"actual\":{\"wifi\":", out);
  ng_public_lease(out, NG_WIFI);
  fputs(",\"ethernet\":", out);
  ng_public_lease(out, NG_ETHERNET);
  const char *error = have ? j.error : "";
  const char *prep = "";
  long camera = 0, printer = 0;
  if (!strcmp(error, "ethernet_exhaust_reboot_prepared")) {
    prep = valid ? ng_public_preparation(&j) : "unknown";
    if (valid && effective.ethernet_support)
      prep = "";
    if (!strcmp(prep, "restarted")) {
      camera = ng_public_patch_pid("camera");
      printer = ng_public_patch_pid("printer");
    }
    if (strcmp(prep, "power_cycle"))
      error = "";
  }
  fprintf(out, "},\"ethernet_preparation\":\"%s\",\"prepared_camera\":%ld,"
               "\"prepared_printer\":%ld,\"last_error\":", prep, camera, printer);
  ng_json_quote(out, error);
  fputs(",\"pending\":", out);
  if (active) {
    long long now = ng_now();
    long long remaining = now >= 0 && j.deadline > now
                              ? (j.deadline - now - 1) / 1000 + 1
                              : 0;
    /* NG_PENDING is also written before the worker attempts auto-confirm.
     * Mirror the HTTP child guard and the manager's exclusive lock. */
    int actionable = j.phase == NG_PENDING && !busy && installed && valid &&
                     remaining > 0 && ng_public_operation_lock() == 0;
    fprintf(out,
            "{\"phase\":\"%s\",\"seconds\":%lld,\"actionable\":%s,"
            "\"interface\":\"%s\",\"ip\":",
            phases[j.phase], remaining, actionable ? "true" : "false",
            j.proof_interface == NG_WIFI ? "wifi" : "ethernet");
    ng_json_quote(out, j.expected_ip);
    fputs(",\"token\":", out);
    ng_json_quote(out, j.token);
    fputs(",\"origin\":", out);
    char origin[160];
    origin[0] = 0;
    if (ng_ipv4(j.expected_ip, NULL))
      snprintf(origin, sizeof(origin), "http://%s:%d/#settings/connection",
               j.expected_ip, j.port);
    ng_json_quote(out, origin);
    fputs(",\"previous_origin\":", out);
    origin[0] = 0;
    if (ng_ipv4(j.previous_ip, NULL))
      snprintf(origin, sizeof(origin), "http://%s:%d/#settings/connection",
               j.previous_ip, j.port);
    ng_json_quote(out, origin);
    fputc('}', out);
  } else
    fputs("null", out);
  char networks[16384];
  size_t n;
  ng_json *doc = malloc(sizeof(*doc));
  fputs(",\"networks\":", out);
  if (doc &&
      ng_read_file(NG_RUN "/networks.json", networks, sizeof(networks), &n,
                   1) &&
      ng_json_parse(doc, networks, n) && doc->v[0].type == '{')
    fputs(networks, out);
  else
    fputs("null", out);
  free(doc);
  fputs(",\"diagnostic\":", out);
  char diagnostic[2048];
  if (ng_read_file(NG_RUN "/last-command.txt", diagnostic, sizeof(diagnostic),
                   &n, 1))
    ng_json_quote(out, diagnostic);
  else
    ng_json_quote(out, "");
  fputs(",\"usb\":", out);
  ng_usb_public_json(out);
  fputs(",\"automatic_selection\":false,\"temporary\":false}\n", out);
}
#endif
