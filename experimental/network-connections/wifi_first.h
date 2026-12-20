/* SPDX-License-Identifier: GPL-3.0-or-later
 * A missing carrier is not evidence that the USB adapter is absent.
 * This probe is only used to defer work. It never grants driver approval. */
#ifndef CC2_WIFI_FIRST_H
#define CC2_WIFI_FIRST_H

static inline int ng_usb_id(const char *port, const char *key, char id[16]) {
  return ng_usb_attribute(port, key, id, 16) &&
         strspn(id, "0123456789abcdef") == 4 && !strcmp(id + 4, "\n");
}

static inline int ng_no_ethernet_device(void) {
  struct stat st;
  /* Reject a bound interface, dangling link, missing net tree or I/O error. */
  if (stat(NG_NET_SYSFS "/wlan0", &st) || !S_ISDIR(st.st_mode) ||
      !lstat(NG_NET_SYSFS "/cc2lan0", &st) || errno != ENOENT)
    return 0;

  DIR *dir = opendir(NG_USB_SYSFS);
  if (!dir)
    return 0;
  int root = 0, absent = 0;
  for (;;) {
    errno = 0;
    struct dirent *entry = readdir(dir);
    if (!entry) {
      absent = root && !errno;
      break;
    }
    const char *name = entry->d_name;
    /* USB interface nodes (port:configuration.interface) have no idVendor.
     * Their parent device is a separate entry in the same directory. */
    if (!strcmp(name, ".") || !strcmp(name, "..") || strchr(name, ':'))
      continue;
    char vendor[16], product[16];
    if (!ng_usb_id(name, "idVendor", vendor) ||
        !ng_usb_id(name, "idProduct", product))
      break;
    if (!strncmp(name, "usb", 3) && name[3] &&
        !name[3 + strspn(name + 3, "0123456789")] &&
        !strcmp(vendor, "1d6b\n"))
      root = 1;
    /* Include unsupported revisions, low-speed devices and duplicates.
     * Only the existing loader can qualify a device or reject it. */
    if (!strcmp(vendor, "0bda\n") && !strcmp(product, "8153\n"))
      break;
  }
  if (closedir(dir) || !absent)
    return 0;
  return lstat(NG_NET_SYSFS "/cc2lan0", &st) < 0 && errno == ENOENT;
}

/* Re-evaluate the live hardware at each decision, including after the
 * native services become ready. No persisted flag, preference or timeout. */
static inline int ng_defer_secondary_lan(const ng_config *c) {
  return c->managed && c->selected == NG_WIFI && c->link[NG_WIFI].enabled &&
         c->ethernet_support && c->link[NG_ETHERNET].enabled &&
         ng_no_ethernet_device();
}

/* Never run single-interface repairs over a live or unreadable wired lease.
 * sw_read also rejects any remaining Ethernet or staged policy rule. */
static inline int ng_static_wifi_alone(const ng_config *c) {
  if (!c->link[NG_ETHERNET].enabled)
    return 1;
  if (!ng_defer_secondary_lan(c))
    return 0;
  struct stat st;
  ng_lease lease;
  if (lstat(NG_RUN "/ethernet.lease", &st))
    return errno == ENOENT;
  return ng_lease_load(NG_ETHERNET, &lease) && !lease.present;
}
#endif
