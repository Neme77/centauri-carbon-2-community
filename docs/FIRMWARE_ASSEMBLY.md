# Assemble the qualified complete firmware

`builder/current/assemble.py` assembles Community **4.5**, CC2 Control **1.2.37**,
and SSH on the exact vendor **02.02.00.03** base. It is an offline image builder;
it does not connect to a printer, install firmware or reboot anything.
The legacy builder and its qualified defaults are unchanged.

## Candidate status

Both variants use the same Control backend and separate model-bound signed slots.
The classic Community display and its optional semi-original kit include
confirmed restart, optional chamber control and the completed-print time-lapse notification. Its GUI, language
library and startup checks must match as a set. See the [touchscreen source](../experimental/native-popups/README.md).
The classic Home reads the selected wired interface as `cc2lan0`, even with Wi-Fi connected.
On both models, Connections checks the boot request and the running printer and camera services before displaying the USB Ethernet prompt. Activation still requires a manual action.
The native external-spool cleanup adapter remains outside both image inventories.
Control 1.2.37 waits for an actionable network decision before offering confirmation or rollback. Manual Z steps of 30 and 50 mm require fresh idle and homing data, zero speed and a destination within both the native limits and 0–256 mm.
The maintainer reported successful installation, LAN and manual Z checks on a classic CC2. Physical validation of the L9 image is pending.

## Hardware scope

Select the target before preparing the inputs. The builder never detects a
printer or downloads a package. Both variants use CC2 Control 1.2.37 and SSH.

| Target | `--variant` | Profile in `builder/current/profiles/` | Inputs | Changed entries | ELEG header |
| --- | --- | --- | ---: | ---: | ---: |
| Classic CC2 (default) | `cc2` | `stock2203.json` | 808 | 831 | 512 bytes |
| CC2L L9 (ST7102) | `cc2l` | `stock2203_cc2l.json` | 235 | 267 | 514 bytes |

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
The reviewed L9 image used 122,683,392 bytes, leaving 11,534,336 bytes.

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

- `cc2-control/VERSION` and `FIRMWARE_VERSION` identify the app and firmware
  family. The complete managed ARM build also needs the repository's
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
  EXTRA_CFLAGS="-mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard -DCC2_RFID_NATIVE_SCAN=1 -DCC2_PANEL_ABI2=1 -DCC2_STATIC_WIFI_EVENTS=1 -Werror"
```

Compare the resulting executable with `panel/slot/cc2-control` in the
profile. The signed slot binds the executable and web assets together.
Changing any of those bytes requires a new signed slot and a new profile.
### Source identity of the signed slots

Both signed slots record the same [frozen Control source archive](https://github.com/Neme77/centauri-carbon-2-community/blob/3c2820abca26f80013c7bc16728d1f9778993f59/builder/current/components/cc2-control/source/source.zip).
The [current checkout snapshot](../builder/current/components/cc2-control/source/source.zip)
restores the repository's CRLF line endings in `src/connections/public.h`.
The signed archive has LF in that header. The remaining 767 entries are identical.
Use the frozen archive for byte-exact reproduction of the signed source input.
Use the matching [migration profile](../experimental/canvas-rfid/lifecycle/migration_profile.h)
from this checkout with the component sources.

| Artifact | SHA-256 |
| --- | --- |
| Source archive recorded by both slots | `0ca9ae08734be0baf39915b7c4c230c8659062b23fe92921961a9820f8efa4e9` |
| Control executable in both images | `a55b512909d4c379a1568005f8ba49572d4a34b045bf1532bc3fcf9dd999d4ec` |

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
  --output /srv/cc2-output/CC2_4.5_1.2.37_SSH.zip.sig \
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
header followed by the unchanged classic and L9 packages in that order.
The container has no separate outer signature. Its two members retain their
own signatures. The offline check compares complete file digests, model
names, ELEG geometry, both lengths and the container digest. It does not
perform a fresh signing operation or verify arbitrary third-party signatures.

~~~sh
python3 builder/current/assemble_combo.py \
  --classic /srv/signed/CC2_4_5_Control_1_2_37_SSH_R4_26_RC.zip.sig \
  --cc2l /srv/signed/cc2l_4_5_Control_1_2_37_SSH_R4_26_L9_RC.zip.sig \
  --output-dir /srv/cc2-output
python3 builder/current/assemble_combo.py --verify \
  /srv/cc2-output/cc2_02.02.00.03_Community_4_5_R4_26_L9_RC.combo.zip.sig
~~~

Use an existing local output directory with room for 238,845,050 bytes.
On POSIX the filesystem must support hard links. Assembly verifies the
temporary file before publishing it and refuses an existing destination.
`--verify` only reads the existing container and requires no separate inputs.

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| CC2 | 110,752,790 | `ca54ddad7760027b5cb26d908c67cf0d12e79d07a3a7dda7db9bf1ce1bcba8da` |
| CC2L L9 | 128,092,196 | `6112becaeb9c661ba5a7cf7fd34de9a6129fe7c5368f213fe32d883a71ad6669` |
| Combo | 238,845,050 | `b01cc05cfa53c9fbf62f06f90ab2b630c4fe4d7d89b33626cf319de41792e1d5` |

Freshly signed packages have different bytes. They require separate review
and a new pair of pins before the Combo builder can accept them. No CLI
option overrides these checks.

## Preserving source bytes across branches

For release comparisons use the [qualified source tree](https://github.com/Neme77/centauri-carbon-2-community/commit/136fea2cfc58f504ece784ca7bf8be5597db5bbe) as the reference for application and native inputs.
The [first promotion comparison](https://github.com/Neme77/centauri-carbon-2-community/actions/runs/51367561238) identified six files whose historical line endings differed between the two branches. The package retains the conventions from the reviewed build.

| Path | Reviewed form | Difference from the previous main branch |
| --- | --- | --- |
| `cc2-control/VERSION` | LF | Control version and line ending |
| `experimental/canvas-rfid/lifecycle/stage_worker.c` | CRLF | Journal validation against the migration profile and line endings |
| `panel_contract.h`, `panel_process.h`, `panel_slots.h`, `sha256.h` under `experimental/canvas-rfid/panel-api/` | LF | Line endings only |

The Control headers `canvas_unload.h`, `nozzle_expansion.h` and `plates.h` have mixed endings in the qualified tree. Leave them byte-exact. The repository's editor configuration records these choices. Before tagging, compare the release tree to the reviewed commit and check the source snapshot pins. Reformatting a source input can invalidate the build even if the compiled behaviour appears unchanged.

## Validation scope

Both R4.26 members passed offline image readback. The Combo SHA-256 above identifies the reviewed container.

On a previous R4.24 classic machine the maintainer installed
Control 1.2.36 as a separate panel update and successfully read two Anycubic tags after reactivation. The host record
does not identify the firmware currently installed on the Canvas.

The CC2L report in [#522](https://github.com/Neme77/centauri-carbon-2-community/issues/522#issuecomment-7968264113)
covers Control 1.2.35 on the previous L7 build. It does not qualify L9.
The optional semi-original kit still needs confirmation on this exact build.
Earlier classic reports covered static Wi-Fi and live video on R4.24,
time-lapse download on R4.23, and display installation and restoration
on R4.22. Ethernet under RFID isolation and the optional chamber accessory
also remain unverified on this revision.

The assembly checks include the public launcher mirrors, the compiled
migration targets, the display file pairs and the rendered lease hook.
The offline recipe check uses the supplied component bytes. It does not
simulate printer installation, power-loss recovery or a Canvas flash.
