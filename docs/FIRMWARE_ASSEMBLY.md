# Assemble the qualified complete firmware

`builder/current/assemble.py` assembles Community **4.5**, CC2 Control **1.2.47**,
and SSH on the exact vendor **02.02.00.03** base. It is an offline image builder;
it does not connect to a printer, install firmware or reboot anything.
The legacy builder and its qualified defaults are unchanged.

## Revision 2

Both variants use the same Control backend and separate model-bound signed slots.
The classic Community display and its optional semi-original kit include
confirmed restart, optional chamber control and the completed-print time-lapse notification. Its GUI, language
library and startup checks must match as a set. See the [touchscreen source](../experimental/native-popups/README.md).
The classic Home reads the selected wired interface as `cc2lan0`, even with Wi-Fi connected.
On both models, Connections checks the boot request and the running printer and camera services before displaying the USB Ethernet prompt. Activation still requires a manual action.
Revision 2 uses the native 4.5 LAN settings for local ElegooSlicer access while WAN is enabled. Both status and upload use the same protected check. This change requires the complete firmware.
Control 1.2.47 waits for an actionable network decision before offering confirmation or rollback. Manual Z steps of 30 and 50 mm require fresh idle and homing data, zero speed and a destination within both the native limits and 0–256 mm.
Control 1.2.47 retains **Remember LAN code** and checks the committed migration evidence for supported historical RFID profiles before offering to archive a stale marker in phase 9. See [validation scope](#validation-scope).

## Hardware scope

Select the target before preparing the inputs. The builder never detects a
printer or downloads a package. Both variants use CC2 Control 1.2.47 and SSH.

| Target | `--variant` | Profile in `builder/current/profiles/` | Inputs | Changed entries | ELEG header |
| --- | --- | --- | ---: | ---: | ---: |
| Classic CC2 (default) | `cc2` | `stock2203.json` | 809 | 832 | 512 bytes |
| CC2L (ST7102) | `cc2l` | `stock2203_cc2l.json` | 236 | 268 | 514 bytes |

Each profile requires its own original 02.02.00.03 RootFS and SWU, signed
application slot and updater bindings. A Combo sales label or a display part
number alone cannot identify the hardware. Never rename a package to change
its target. The non-Carbon C2 and C2L use different firmware.

## Explicit external inputs

The repository supplies the assembly code, runtime templates and the complete
relative input inventories. Supply a separate directory for each variant.
The table describes the classic inputs. Each profile lists the exact paths
and SHA-256 values for its hardware.

| Directory | Required content |
| --- | --- |
| `vendor/` | Decrypted official `swu.plain` and its original `rootfs` image. |
| `tools/` | The qualified Linux SquashFS 4.6.1 `mksquashfs` and `unsquashfs`. |
| `rootfs-delta/` | Qualified native modules, launchers and Connections source/runtime tree. |
| `native/` | Patched vendor executables, display module, application, updater and HTTPS helper. |
| `images/` | The qualified display resources at their image-relative paths. |
| `ssh/` | Qualified OpenSSH program, init script and configuration. |
| `panel/` | Managed supervisor, signed application slot, API/RFID helpers, admission readers and defaults. |
| `stable/host` | Pinned host migration worker for the new base. Treat it as a prepared input on both models. |
| `handoff45/` | Native OTA coordinator, loader and service entry. |
| `r413/` | Host guard installer, passive filter, marker template, two boot scripts, the manual Canvas worker and its original .44 input. |
| `r418/` | The active host decoder for the classic board. It runs from ROM. |
| `migration45/` | RFID migration worker, lifecycle components, pinned recovery profile, launch hook and API metadata. |
| `r4/` | Automatic migration helper and display-aware printer boot script. |

### CC2L input differences

For the L, use `builder/current/components/printer/cc2l/` in the component
staging area. Its `migrating-printer.init` and `ota-handoff.sh` correspond
to `r4/printer.init` and `handoff45/launch.sh`. Its `trusted-base.h` goes
beside `updater/verify.c` when preparing the L update worker. Leave the
canonical classic sources untouched. The CC2L supervisor, slot admission,
signed slot, update worker, coordinator, capture and API metadata must
match the L profile even when the Control executable is shared.

The L keeps the original ELEGOO GUI, display driver, fonts, images, daemon
and SWU description. Omit the classic `images/` tree and display module.
The L launcher waits for the firmware handoff and delegates to ELEGOO.
It does not align classic Home resources. The L image limit of 128 MiB
per RootFS slot comes from the partition report in [#522](https://github.com/Neme77/centauri-carbon-2-community/issues/522).
The reviewed Revision 2 CC2L image used 123,789,312 bytes, leaving 10,428,416 bytes.

The builder uses **prepared component inputs**. Component compilation/qualification is a separate step. The accepted
components can be reused without running their previous matrices. Missing,
changed, extra or linked input files are rejected. The signed slot must contain
the exact profiled application files and the 4.5 native bindings.

Vendor images, prepared binaries, AES material and private signing keys are not
committed to Git. Obtain restricted inputs through the existing authorized
project build/release process. A checkout alone does not provide those inputs;
there is no hidden download or fallback to another firmware family.

Keep the RSA private key and the 32-byte vendor AES key outside the input bundle.
The already qualified panel slot is reused with its existing Ed25519 signature;
no panel private key is needed to assemble this image. Both the original and
Community outer signing modes require an explicit matching RSA key.

## Exact source bytes for preparing components

The repository retains CRLF in thirteen existing C files and headers. The qualified
component build used LF copies of those files. In a separate staging area for
component compilation, overlay the following export onto a copy of the
checkout, preserving its relative paths.

~~~sh
python3 builder/current/qualified_sources.py --manual-canvas /tmp/cc2-45-lf
~~~

Choose a new directory outside the checkout. The exporter checks the thirteen
SHA-256 digests before writing. It leaves the canonical Control archive and
the checkout unchanged. Use these bytes for the embedded Connections source
copies too. Other files stay byte-exact. The assembly step still requires
all prepared inputs to match the original signed profile.

## Mapping the repository to the signed profile

- Read `VERSION` and `FIRMWARE_VERSION` inside `components/cc2-control/source/combo.zip` under `builder/current/` for the reviewed app and firmware family. Extract into a fresh staging copy under `cc2-control/` before building. Keep the checkout and development snapshot intact. The complete managed ARM build also needs the repository's
  `experimental/canvas-rfid` headers. Build from the repository root with
  the qualified toolchain and the flags below when preparing that component.
  The standalone panel snapshot is useful for source review. It does not
  contain the external RFID headers or a signed application slot.
- `experimental/network-connections/` contains the manager and the Wi-Fi
  lease hook template. Use the exported LF versions of both boot headers.
  Include `wifi_first.h`, `static_wifi.h` and `static_links.h` in the
  manager source directory. Build the manager first and verify its digest
  against the profile and the Control header `src/connections/pin.h`.
  The same manager digest is required in both copies of the startup
  script and in `native-preload.sh`. Control uses `static_wifi_events.h`
  and `static_events.h` to schedule checks on managed static links.
  Use the matching Control executable, signed slot, update worker and
  migration API metadata together. A standalone panel upgrade leaves
  the installed network manager unchanged.
  The installed hook delegates to the immutable
  `/opt/inst/cc2-connections/native-set_lan.sh`. Its two installed copies
  have the same digest. The template retains the standalone delegate.
- `builder/current/components/connections/runtime/` carries the firmware
  launch and profile scripts. On classic CC2, `components/printer/runtime/migrating-printer.init`
  matches `r4/printer.init`. The other printer runtime sources match
  `handoff45/launch.sh` and `migration45/launch.sh`. Keep vendor executables
  and the vendor-derived service input in the private bundle.
- `experimental/canvas-rfid/lifecycle/auto444.c` and `base_migration.c` use
  `builder/current/components/printer/include/base45_target.h`. The target
  pins bind the native executable, transfer worker, guard and recovery profile.
  Use the include directories `experimental/canvas-rfid/host`,
  `experimental/canvas-rfid/lifecycle` and `builder/current/components/printer/include`.
- In the private run_printer.sh input, replace the single reactor launcher
  path with /rom/opt/inst/cc2-rfid-base-migration/reactor413.sh. Use the
  exact reactor413.sh and extensions413.sh from components/printer/runtime.
  The r413 directory name is retained for compatibility. Its contents are
  bound to this profile, including the updated selector and filter.
- Build align-guard from experimental/canvas-rfid/host/install_guard.c.
  Build isolate.so from passive416.c and rfid_guard.c in that directory
  with native2203_compat.h pre-included, CC2_NATIVE_STOCK13 and the
  qualified 2203 addresses. Keep the legacy payload library intact for
  journal and profile validation.
- For the active decoder use `host/native_module418.c` and `host/rfid_guard.c`
  from `experimental/canvas-rfid`. Build a shared ARM library with the same
  2203 pre-include and stock compatibility definitions, RF_REQUIRED_NATIVE=1
  and RF_COMPONENT set to the string "/opt/usr/cc2-rfid". Install the pinned
  output as `r418/libcc2-rfid-418.so` in the input bundle. The target path
  is `/rom/opt/inst/cc2-rfid-base-migration/libcc2-rfid-418.so` at runtime.
  Use this path for CT_MODULE and CV_MODULE, and its SHA-256 for
  SC_STRICT_SHA, CT_MODULE_SHA and CV_MODULE_SHA. The Ethernet qualifier
  in `components/connections/runtime/activate.sh` checks this mapping.
  In isolation the same qualifier accepts the exact passive preload
  from the launcher after verifying its ROM digest and executable mapping.
  It does not consult the quarantined RFID folder. A hold marker alone
  never authorizes a module. Update the network payload's SHA256SUMS
  and both assembly profiles when changing the qualifier.
  Keep the original generic launcher in the embedded sources.
- After the decoder guards are installed, an optional channel failure
  cancels capture without exiting the controller. Check
  `rfid_channel_fault` on `/api/rfid/lifecycle` before considering any
  Canvas action. A channel fault blocks reconciliation. It does not
  establish what firmware is on the physical Canvas.
- For this target use the --manual-canvas LF export in the staged source tree
  for coordinator.c. It binds the strict check in stage_worker.c to the
  ROM decoder and pins the digest check and both exec arguments in
  normal_flow.h to the ROM manual-worker. Set SC_TRANSFER_SHA to that
  worker's hash and SC_RUN_SHA to the selected run_printer.sh hash. Use
  /rom/opt/inst/cc2-rfid-base-migration/stock44.bin for SC_ORIGINAL and
  CV_ORIGINAL. The manual worker uses canvas_worker.c with CV_COORDINATED
  and CV_NATIVE_RESTORE_GUARD. The archive retains the legacy source path
  for other profiles. Assembly uses the supplied pinned binaries.
- Follow `panel.api` in the profile. It selects the complete `migration45/api/`
  set. The earlier `panel/api/` files are still in the input inventory.
  Substituting either older program breaks the runtime binding.
  For the coordinator, the three compiler definitions `SC_MANAGER_SHA_444`,
  `SC_MANAGER_SHA_07` and `SC_MANAGER_SHA_HU` all use the SHA-256 string of
  `panel.manager`, the installed CC2 Control supervisor. Reuse the qualified
  native definitions and set `SC_PANEL_ABI2`, `SC_IMMUTABLE_BOOT`,
  `SC_STOCK_BOOTSTRAP` and `SC_NATIVE_RESTORE_GUARD` to `1`. Build capture
  after the coordinator using the new coordinator digest as `CT_GUARD_SHA`.
  Verify both digests against `app-integration.json`. The Wi-Fi manager and
  the panel backend have their own distinct hashes.
- The two native Home menu profiles live under `experimental/native-popups/`.
  The Community pair ships only in the classic image. See the
  [panel installation boundaries](FIRMWARE_PANEL_INSTALL.md).

```sh
# CROSS must name the qualified ARM toolchain prefix, including its trailing dash.
make -C cc2-control build/cc2-control CROSS="$CROSS" CC="${CROSS}gcc" \
  EXTRA_CFLAGS="-mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard -DCC2_RFID_NATIVE_SCAN=1 -DCC2_PANEL_ABI2=1 -DCC2_STATIC_WIFI_EVENTS=1 -DCC2_MANAGED_GZIP_INDEX=1 -DCC2_MANAGED_GZIP_LOCALES=1 -Werror"
```

Compare the resulting executable with `panel/slot/cc2-control` in the
profile. The signed slot binds the executable and web assets together.
Changing any of those bytes requires a new signed slot and a new profile.
### Source identity of the signed slots

The [Combo source archive](../builder/current/components/cc2-control/source/combo.zip) and [development snapshot](../builder/current/components/cc2-control/source/source.zip) contain the same 830 files byte for byte. The two signed slots record the Combo source hash. Keep both archive pins independent.

Both slots contain the same gzip-compressed start page and 12 translations. The input profiles pin the exact bytes stored on the device. Assembly checks the complete set of web paths, gzip headers and decompressed content against the plain files in `combo.zip`. Recompressing a file can change its digest.

| Artifact | SHA-256 |
| --- | --- |
| Source archive recorded by both slots | `5eb15d3ff7c61b3304655ca1b4b1ad2520cdfd707d2209f5642321ad6a1406ba` |
| Development source archive | `5eb15d3ff7c61b3304655ca1b4b1ad2520cdfd707d2209f5642321ad6a1406ba` |
| Control executable in both images | `112071754ab417272358d781578362b25d1fdca8db89837846e8146d96fee5bd` |

## Read-only composition check

Run with Python 3.11 or newer, on Windows or Linux:

```sh
# Choose the command for your prepared directory.
python3 builder/current/assemble.py --inputs /srv/cc2-inputs --verify-inputs
python3 builder/current/assemble.py --variant cc2l --inputs /srv/cc2l-inputs --verify-inputs
```

This verifies the input closure, all pins, panel payload/binding closure, runtime
templates and the complete output recipe. It also checks the network
manager, native launchers, RFID recovery profile and API bindings. It regenerates the 28 bootstrap files
in memory and compares their exact bytes and modes with the qualified candidate.
Each recipe accounts for its complete inventory delta, including directories
and boot links. The image audit also requires exactly one removal. Before
removing the Canvas OTA image in the private extraction, assembly checks
both original .44 copies against the same size and digest and rejects
additional Canvas payloads. The recovery copy stays in ROM. Input
verification writes no files and needs no private key. This mode does not
claim to have built an image or verified a fresh package signature.

## Assemble and verify a new signed package

Use Linux as root (Ubuntu under WSL is supported), with Python 3.11+, OpenSSL
supporting Ed25519, `cpio`, and at least 1.8 GiB of free scratch space. The pinned
SquashFS programs come from the external inputs. Choose new work/output paths;
their parents must exist. Work, output, inputs and keys are separate locations.

```sh
sudo python3 builder/current/assemble.py \
  --inputs /srv/cc2-inputs \
  --work /var/tmp/cc2-assembly \
  --output /srv/cc2-output/CC2_4.5_1.2.47_SSH.zip.sig \
  --signing-mode community \
  --private-key /secure/community-rsa.pem \
  --aes-key /secure/vendor-aes.bin
```

For CC2L, add `--variant cc2l`, use `/srv/cc2l-inputs` and choose separate
work and output paths with the `cc2l_` model prefix on the package.
The variant applies to the inner SWU, manifest and outer ELEG envelope.

Use `--signing-mode stock` with the matching original RSA key when preparing an
authorized original-trust bootstrap package. No signing key is selected from a
default private-key path. Public verification keys remain pinned in the builder.

The builder authenticates the retained signed panel, extracts the pinned vendor
RootFS, places only the enumerated components, sets the qualified directory/file
modes and boot links, and audits the result against the complete accepted delta.
It checks the console device, mount point, service entries, SSH dependencies and
retained Canvas payload before packaging. The official bootloader and kernel remain
unchanged in the SWU. Only the classic recipe replaces display and animation resources.
It does not request a user-data reset or Canvas flash.

The existing packager then compresses and re-extracts the whole RootFS, comparing
every file byte, mode, link and device node. It rebuilds and re-extracts the SWU,
signs the inner firmware, manifest and outer envelope, and verifies all three
signatures and the decrypted package contents before publishing the new output.

`assembly-result.json` and `inventory-delta.json` remain in the work directory.
An existing work/output path is refused, and a failed build retains its scratch
instead of retrying automatically. Image assembly is separate from permission
to install or publish a release.

Reproducibility here means the same qualified filesystem contents, permissions,
links, native bindings and package semantics. Encrypted package bytes and their
SHA-256 can differ because each build uses fresh encryption IVs and container
timestamps. IVs are not fixed or reused to force identical encrypted artifacts.

## Assemble or verify the reviewed Combo

Run `builder/current/assemble_combo.py` with Python 3.11+ on a PC. It uses
the exact pair of previously verified signed files. It writes a 64-byte ELEL
header followed by the unchanged classic and CC2L packages in that order.
The container has no separate outer signature. Its two members retain their
own signatures. The offline check compares complete file digests, model
names, ELEG geometry, both lengths and the container digest. It does not
perform a fresh signing operation or verify arbitrary third-party signatures.

~~~sh
python3 builder/current/assemble_combo.py \
  --classic /srv/signed/CC2_4_5_Stable_Edition_Rev2_SSH_Control_1_2_47.zip.sig \
  --cc2l /srv/signed/cc2l_4_5_Stable_Edition_Rev2_SSH_Control_1_2_47.zip.sig \
  --output-dir /srv/cc2-output
python3 builder/current/assemble_combo.py --verify \
  /srv/cc2-output/cc2_02.02.00.03_Community_4_5_Stable_Edition_Rev2_1_2_47.combo.zip.sig
~~~

Use an existing local output directory with room for 241,056,944 bytes.
On POSIX the filesystem must support hard links. Assembly verifies the
temporary file before publishing it and refuses an existing destination.
`--verify` only reads the existing container and requires no separate inputs.

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| CC2 | 111,858,732 | `5376141bec23163bdd27f8cc259e5dd80f16bba41366ea121a224f3d62ed33af` |
| CC2L | 129,198,148 | `e778b469bd89200f241dcc40f7ab00e7e1577d5824aebcd5979a31407d9ef96f` |
| Combo | 241,056,944 | `04296720d6a2de16816f608b3443bdfa6c3e7281d56dd7cf95752a5db41d5f10` |

Freshly signed packages have different bytes. They require separate review
and a new pair of pins before the Combo builder can accept them. No CLI
option overrides these checks.

## Preserving source bytes across branches

Keep the supplied line endings. Compare the development snapshot to the commit it records and compare the Combo snapshot to the reviewed profile. Refreshing a catalog signing tool must leave the Combo inputs untouched.

## Validation scope

On the first Revision 2 build, Neme77 confirmed startup, RFID and a local ElegooSlicer upload by IP and LAN code on a classic CC2 with an ELEGOO account connected and LAN Only off. @wannabe1st confirmed CC2L startup. Neme77 then verified the corrected idle timer on a classic CC2 using the manual panel update. The earlier offline checks covered 36 CC2 and 21 CC2L panel sources. For this build, both signed images passed offline readback. The four additional simulations covered the first Revision 2 panel and the corrected manual panel on each model. Assist and the classic display kit were checked offline.

The assembly checks include the public launcher mirrors, the compiled
migration targets, the display file pairs and the rendered lease hook.
The offline recipe check uses the supplied component bytes. It does not
simulate printer installation, power-loss recovery or a Canvas flash.
