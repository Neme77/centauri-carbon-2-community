"""Build the static network fixtures from current sources using only local stubs."""
from pathlib import Path
import subprocess
import tempfile

NET = Path(__file__).resolve().parent
APP = NET.parents[1] / "cc2-control/src"


def between(path, first, last):
    text = path.read_text(encoding="utf-8")
    assert text.count(first) == 1, (path, first)
    start = text.index(first)
    return text[start:text.index(last, start)]


def startup(net, app, work):
    # Exercise the real decision functions against synthetic hardware.
    camera = "static inline int ng_wait_camera_link(", '#include "static_wifi.h"'
    boot = net / "boot.h"
    sw = net / "static_wifi.h"
    body = [
        between(boot, *camera),
        between(net / "bootstrap.h", "static inline int ng_boot_absent_lan(",
                "static inline int ng_release_owned_routes("),
        between(sw, "enum {", "/* Read only"),
        between(sw, "static inline int sw_reconcile(", "#endif"),
        between(boot, "static inline int sw_boot_confirm(", "/* Exit 75"),
        between(boot, "static inline int sw_boot_static(", "static inline int sw_early_profile("),
        between(boot, "static inline int sw_boot_dhcp_fallback(", "static inline int ng_boot_run("),
        between(boot, "static inline int ng_boot_run(", "static inline int ng_ensure_boot("),
        between(app / "static_wifi_events.h", "static pid_t sw_start_check(",
                "  int helper = connections_program()") + "  (void)audit; return 1;\n}\n",
    ]
    (work / "branches.inc").write_text("\n".join(body), encoding="utf-8")
    return [line.split("// ", 1)[1] for line in
            (net / "test_static_startup.c").read_text(encoding="utf-8").splitlines()
            if line.startswith("  case ") and "// " in line]


def links(net, app, work):
    sw = net / "static_wifi.h"
    evt = app / "static_wifi_events.h"
    pieces = [
        between(net / "core.h", "#define NG_SCHEMA", "typedef struct {\n  int op,"),
        between(net / "state.h", "typedef struct {\n  uint32_t schema;\n  int present", "static inline").split("} ng_lease;")[0]+"} ng_lease;",
        between(net / "platform.h", "#define NG_ETH_TABLE ", "static inline const char *ng_tool"),
        between(net / "io.h", "static inline const char *ng_name", "static inline int ng_live_ip"),
    ]
    (work / "types.inc").write_text("\n".join(pieces), encoding="utf-8")
    def gate(path, name):
        return between(path, "static pid_t sw_start_check(", "  int helper = connections_program()").replace(
            "static pid_t sw_start_check", "static int "+name) + "  (void)audit; return 1;\n}\n"
    body = [
        between(net / "core.h", "static inline int ng_config_valid(", "static inline void ng_defaults("),
        between(net / "wifi_first.h", "static inline int ng_static_wifi_alone(", "#endif"),
        between(sw, "enum {", "static inline int sw_parse("),
        '#include "static_links.h"',
        between(net / "boot.h", "static inline int sw_late_check(", "/* Never compete"),
        gate(evt, "check_selected"),
        between(evt, "typedef struct {", "static int sw_subscribe("),
        between(evt, "static void sw_tick(", "#else"),
    ]
    (work / "links.inc").write_text("\n".join(body), encoding="utf-8")
    return [s.split("// ", 1)[1] for s in (net / "test_static_links.c").read_text(encoding="utf-8").splitlines()
            if s.startswith("  case ") and "// " in s]


def main():
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        for group, prepare in (("startup", startup), ("links", links)):
            cases = prepare(NET, APP, work)
            source = NET / ("test_static_" + group + ".c")
            binary = work / group
            assert len(cases) == (16 if group == "startup" else 23)
            subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-I", work,
                            "-I", NET, "-I", APP, source, "-o", binary], check=True)
            for i, case in enumerate(cases):
                subprocess.run([binary, str(i)], check=True)
                print("PASS", group, case)


if __name__ == "__main__":
    main()
