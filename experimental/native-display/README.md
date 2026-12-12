# Native display refresh

Optional presentation changes for the exact supported CC2 native display.
The native printing, Canvas, motion, calibration, account and camera handlers
remain responsible for their functions. This is not a replacement printer UI.

## What changes

- Obsidian surfaces, cyan interface accents, native-size icons and a reorganized
  Home with the original printer artwork and its native light-state updates.
- A larger CC2 Community startup mark with a loading bar. The native readiness
  and Canvas subscription callbacks are retained.
- Native language-dependent labels; the CC2 Community name stays unchanged.
- Read-only LAN IPv4 and link speed in the existing WLAN information panel.
  The row refreshes when the native page is opened, without a popup or an added
  polling timer, worker thread, Wi-Fi request or network configuration action.
- Green Wi-Fi, fan selection/checkmarks and print-history accents become cyan.
  Original printer/Canvas illustrations, filament colours and warning/error
  resources are not recoloured.
- The five `ctl_*` fan backgrounds use the same dark page/card palette as the
  other panels. Only their connected flat backgrounds and rounded edges change;
  dimensions, alpha, embedded illustrations and button artwork stay unchanged.

## Source and provenance boundary

No ELEGOO executable, original illustration, native font, or recoloured vendor
glyph is distributed here. Supply your own legally obtained exact native
executable and stock theme resources. Build output is vendor-derived and stays
private pending a separate distribution/licensing decision.

`patch-plan.json` is the bounded presentation patch. `display_payload.S` contains
the authored fixed-address ARM extension, with literal pools and strings kept as
explicit words; `home-proof.json` and `network-proof.json` identify native calls,
hooks and addresses. The patcher first inserts an empty RX extension so the
shifted native RW data is **not** copied into the patch. It verifies the complete
input, expansion, each changed span and final output hashes.

`assets/svg` and `assets/png` contain newly authored interface art. Lucide-derived
icons retain the accompanying ISC notice. No font files are included. PNGs are
the pinned installation assets; SVG editing/rasterization must regenerate their
manifest before use. `png_palette.py` derives 50 selected cyan glyphs from exact
locally supplied stock PNGs, preserving their dimensions, alpha and non-green
pixels. Five additional recipes select the connected fan backgrounds from a
pinned seed, preserving disconnected matching greys within the artwork. Each
recipe pins the input hash, dimensions, selected pixel count and output RGBA hash.
The same input PNG bytes were verified on the supported .07 and .13 bases.
It uses a lossless standard-library PNG encoder; its compression differs
from the earlier private preview's renderer.

## Private build

```sh
python3 package.py --native /private/ec-eeb001-gui \
  --stock-images /private/theme_default --baseline clean \
  --output /private/native-display-component.tar.gz
```

Baselines are explicit: `clean`, the accepted prior preview `r4`, or
`reflash-r4` (restored stock executable and the exact retained R4 resource set).
They never accept arbitrary mixtures. The printer installer checks every target
hash before replacement, keeps rollback files, verifies copied files, and changes
disk files only. No process is stopped or restarted. A complete manual reboot
of the idle printer is required to load the new display.

Use the cumulative installer after qualification; do not manually extract this
component into system directories. Keep SSH access and rollback backups.

### G-code thumbnails on firmware base 02.01.01.07

The current firmware builder applies `patch_thumbnail.py` after the reviewed
Community display patch. `thumbnail.c` reads the declared Base64 length and
closing marker. It accepts up to 1 MiB of encoded PNG data and dimensions up to
1024×1024. Incomplete blocks use the native missing-thumbnail path. Large PNGs
are scaled to fit the native preview area. The file list and print history keep
their existing positions for the smaller previews.

`thumbnail07.json` contains only authored ARM code and its build pins. To
regenerate it with the ARM GCC 15.2.0 toolchain, supply the pinned .07 GUI
produced by the Community display patch:

```sh
python3 patch_thumbnail.py /private/community-gui /private/thumbnail07.json --build-plan
```

On the target CC2 running the .07 base, a 512×512 preview spanning 333 lines
was visible in the file list, print history and file details after restart.
All three caches matched the embedded PNG by SHA-256. The test used the
existing G-code with the printer idle.

## Validation and limits

```sh
python3 test_sources.py
python3 test_native_installer.py
```

The public tests use authored or synthetic inputs and fake local APIs. Installer
tests exercise dash and BusyBox, cold/Idle guards, transactions, damaged or
foreign files, symlinks, copy failure and exact recovery; they never execute a
vendor program. Private replay evidence records 114 bounded ARM scenarios with
native calls stubbed. Replay does not prove physical-device behaviour.

The preceding full-display preview was accepted on the owner's CC2, including
LAN display information. The latest cyan/inline-LAN refinement passed its private
offline installer gates; physical acceptance of the cumulative candidate remains
pending. Do not infer complete hardware certification from these checks.

## Large G-code previews on base .13 (offline review)

The original bounded thumbnail reader and sizing correction were authored by
@beanbo in [PR #411](https://github.com/Neme77/centauri-carbon-2-community/pull/411),
commit `883f96bd978d74dcb3a11a89ecc20262de57d5a2`. The original C source,
.07 patcher and .07 payload plan are retained here unchanged. The .07 builder
applies that correction as described above.

`patch_thumbnail13.py` adapts those authored routines to the exact reviewed
multilingual GUI on ELEGOO `02.01.01.13` (input SHA-256
`9a31c54518a290d99340e02c89b2b21e103a0fb7085003cbd9498322f8de5799`).
This is the previously tested language/back-button GUI, not the stock .13
executable and not every Community GUI. Other binaries are refused.

The .13 libc imports were resolved from ELF dynamic symbols and the LVGL
addresses from native function symbols. The seven hooks verify their original
instructions and native call targets. The payload uses a verified zero-filled
RX gap; the patcher checks the resulting branch ranges and permits changes only
to those hooks, the payload span and RX sizes. Existing language code and
resources remain byte-identical.

Build/review commands (private inputs and outputs):
```sh
python3 experimental/native-display/patch_thumbnail13.py /private/multilingual-gui \
  /private/thumbnail13.json --build-plan --cross /path/to/arm-toolchain-prefix-
python3 experimental/native-display/patch_thumbnail13.py /private/multilingual-gui \
  /private/gui-with-thumbnail-fix
python3 -m unittest discover -s builder/current/tests -p 'test_native_thumbnail*.py'
```

The committed .13 plan was built with ARM GCC 6.5.0 and produces SHA-256
`607dce1bae40f19a82f2318a71f769cf2394e2fc45d84090dcd308a0bc686c9e`.
A different compiler may produce a different plan; that requires a separate
source/output review rather than silently replacing the committed identity.

Private .13 review passed the six authored host test methods, ten parser cases
compiled for ARM and run through qemu-arm, and ARM sizing fixtures. The exact
input, native call targets and unchanged language bytes were checked.
The geometry fixtures simulate LVGL; they do not execute the vendor GUI/LVGL
implementation. This is not a .13 hardware test. File-list, file details,
history, the language menu and back navigation still need physical acceptance
on .13 before release integration. No installer or signed firmware is supplied,
and RFID, printer services and boot configuration are outside this change.


## Control-page follow-up

The standard theme draws its chamber temperature glyph inside
`ctrl_prepare_bg_mid.png`. Adding the alternate-theme `ctl_box_temp_64x55.png`
alone does not restore that glyph. The authored standard backdrop now retains
the chamber thermometer in its original temperature cell. The two numeric
keypad backdrops use the dark card surface and keep the original dimensions
and nozzle/bed pointers; the native blue keys and white labels are unchanged.

The fan detail container and its plus/minus bar are different LVGL objects.
After the existing popup colour step, the .13 builder also replaces the three
exact inline colour constructions for those bars. It validates every span
before changing bytes and preserves the object/state registers, file size,
following LVGL calls, events, labels and geometry. Missing, repeated or
already-modified patterns are refused.

Neme77 reported successful operation after a complete manual reboot of the
4.5 candidate on 12 December 2026. Its display patch used the same three colour
replacements and the exact authored images in this tree. Four ARM rendering
call replays and three image checks passed during that trial, followed by two
Tina disk-transaction admission cases. Those unchanged results are reused.
The legacy .13 builder binding is checked separately against its supplied
input; it is not presented as a new physical .13 test. New vendor-free tests
cover the public builder composition and refuse missing/foreign spans.

This display change does not install firmware, restart services, enable an
EXHAUST control or alter Canvas, RFID, credentials, calibration or boot policy.
The private firmware startup and EXHAUST activation fixes are tracked apart
from this display-only change. No vendor executable or image is distributed.
