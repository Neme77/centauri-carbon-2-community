# Architecture

CC2 Control is a small static service designed for the resources available on the Centauri Carbon 2.

## Runtime components

| Component     | Responsibility                                            |
| ------------- | --------------------------------------------------------- |
| `cc2-control` | HTTP API, static UI, printer state and safety policy      |
| MQTT client   | Printer telemetry and supported control requests          |
| Panda bridge  | Compatibility endpoints on port 7125                      |
| Web UI        | Dashboard, files, Canvas, levelling, console and settings |
| procd service | Startup ordering, supervision and clean restart           |

The backend is written in C and serves the single-page UI from `cc2-control/web/index.html`, with its translations loaded from `cc2-control/web/locales/<code>.json` at `/i18n/<code>.json`. The default build ships the start page and translations only as gzip members. `cc2-control/installer/install-on-printer.sh` installs them as `index.html.gz` and `locales/<code>.json.gz` without compressing anything on the printer. The service sends the stored member with `Content-Encoding: gzip` to clients that accept gzip and streams the decoded content to other clients. Both the stored and decoded sizes are limited to 1 MiB for the start page and 256 KiB per translation (`WEB_INDEX_MAX_BYTES` and `WEB_LOCALE_MAX_BYTES` in `cc2-control/src/main.c`). The page also refuses a translation above 262144 characters. An oversized file gets HTTP 500 with a plain-text reason, and `cc2-control/tests/test_web_size_limits_static.py` fails earlier (900 KiB and 230 KiB). For legacy builds that ship plain files, the installer also makes gzip copies if `gzip` is available and succeeds. The service uses a copy only if its trailer and decoded payload match the CRC-32 and length of the plain file (`cc2-control/src/gzip_check.h`). If the copy is missing, stale or damaged, the service sends the plain file. Persistent state belongs under `/opt/usr/cc2-control`; immutable application files belong under `/opt/inst/cc2-control`.

## Safety boundary

Routine operations use explicit backend actions. Arbitrary G-code remains protected, dangerous operations require confirmation and printer-state guards are enforced server-side rather than relying only on disabled UI controls.

## First-run setup

The LAN access code is stored only on the printer. After the first successful registration, CC2 Control exits cleanly and procd restarts that service alone. Printer firmware, Klipper, Canvas and the MQTT broker are not restarted.
