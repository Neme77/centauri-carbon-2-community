# Long-press pop-ups on the Home screen

Optional native pop-ups for the CC2 Community V4.4.4 touchscreen:

- **Long-press the Nozzle card** to choose the installed nozzle. Nozzles come
  from the CC2 Control plate library. The installed one is marked and nozzles
  without a bed-mesh measurement are labelled; any nozzle can be chosen, as on
  the Plates page (the mesh belongs to the plate, the nozzle adds its Z
  correction).
- **Long-press the Build plate card** to choose the plate and bed mesh: one row
  per measurement (temperature and nozzle), the active one marked. If the mesh
  is not loaded in the printer yet, the pop-up asks before the restart that
  loading it needs.

The pop-ups use the same CC2 Control requests as its Plates page
(`GET /api/plates`, `POST /api/plates/nozzle/select`, `POST /api/plates/mount`)
on `127.0.0.1:8081`. A choice is sent only while the printer reports Idle. A tap
on Close or outside the panel closes it. Only long presses are handled; short
taps are left to the screen program.

## How it works

The pop-ups are LVGL objects created by the screen program itself, in its own
fonts and the CC2 Community palette, on LVGL's top layer. Nothing draws over
the screen from outside and no other process is involved.

`nui.c` is compiled for the printer and written into an owner-supplied copy of
the screen program by `patch.py`. The file keeps its size and layout:

- the payload's code and constants (about 11 KB) go into the zero-filled space
  between the end of the program's executable segment and its first writable
  page; the executable segment's size grows to cover them;
- the payload's state (about 3 KB, zero-initialised only) goes directly after
  the program's BSS; the writable segment's memory size grows to cover it.
  The payload has no initialised writable data, and the build refuses one that
  does;
- the Home view's show entry in the program's view table points at
  `nui_home_show`, which calls the original function first and then attaches a
  long-press handler to the Nozzle and Build plate cards (found by their
  position and size; a one-second LVGL timer re-checks);
- every LVGL and C library function the payload calls is resolved at build
  time to the program's own code and PLT entries, read from the supplied
  program with `nm` and `objdump`.

`build.py` asks `patch.layout()` where that room is in the supplied program and
links the payload there. `patch.apply()` then checks that only the payload
bytes, the two segment sizes, the `.bss` section size and the one view-table
word differ from the input.

Only the exact V4.4.4 screen program
(`607dce1bae40f19a82f2318a71f769cf2394e2fc45d84090dcd308a0bc686c9e`, the
multilingual ELEGOO 02.01.01.13 display with the large G-code preview fix from
`experimental/native-display`) is accepted, both by the build and by the printer
installer. Other versions are refused rather than guessed.

## Source and provenance boundary

No ELEGOO executable, image or font is included, and the vendor program is never
executed by the build or the tests. Supply your own copy of
`/opt/bin/ec-eeb001-gui` from a printer running CC2 Community V4.4.4. The build
output is derived from it and stays private, as for `experimental/native-display`.

## Build

Requires the `arm-linux-gnueabihf-` GCC and binutils (set `CROSS` for another
prefix):

```sh
python3 build.py --gui /private/ec-eeb001-gui --out /private/native-popups
```

The output directory gets the patched `ec-eeb001-gui`, `nui.elf`, `syms.ld`,
the generated `link.ld`, and `manifest.json` with the input, output and payload
SHA-256 and the addresses used.

## Install, check and remove on the printer

Copy `manage.sh` and the build directory to the printer, then as root:

```sh
sh manage.sh status
sh manage.sh install /opt/usr/native-popups-build
sh manage.sh remove
```

`install` requires the V4.4.4 screen program, a build whose file matches
its manifest, and an Idle printer. It keeps a copy of the stock program in
`/opt/usr/cc2-native-popups/`, replaces `/opt/bin/ec-eeb001-gui` through a
verified temporary file and does not stop or restart anything. `remove` puts the
kept stock copy back the same way. Neither touches a screen program it does not
recognise. A complete reboot of the idle printer loads the change.

A firmware reinstall, or a CC2 Control update that delivers a screen program,
puts back the unpatched one; run `install` again afterwards. The
`experimental/native-display` installer pins the exact screen program it
replaces, so run `remove` before installing a display update.

## Validation and limits

```sh
python3 test_patch.py      # synthetic ARM executable, patched and run under qemu-arm
python3 test_nui.py        # pop-up logic on the host with a fake LVGL; ARM compile
python3 test_manage.py     # installer against a temporary root, dash and BusyBox
```

The tests use synthetic inputs only.

On a CC2 Combo with V4.4.4 and CC2 Control 1.2.30: `manage.sh install` replaced
the screen program and, after a reboot, the patched program started at boot
with Home showing normally and the Canvas connected; both pop-ups open on a
long press and list the saved nozzles and plate measurements; Close and a tap
outside the panel close them; choosing HyperCHT 0.4 and then HyperCHT 0.6 again
from the Nozzle pop-up applied each nozzle's Z correction through CC2 Control
(0.17 mm, then 0.035 mm) and closed the panel. Not yet exercised on V4.4.4:
loading a bed mesh that needs the restart.

Earlier, the same pop-up source was tested on a CC2 Combo with V4.4.3 and
CC2 Control 1.2.26: both pop-ups open on a long press, list the saved nozzles
and plate measurements, and close; the patched program starts at boot.
Choosing nozzles switched between two measured nozzles and an unmeasured one
and back. Choosing a bed mesh sends the same requests as the Plates page; that
path is covered by the host tests but has not yet been exercised on the printer.
A Chamber (DragonBreath) pop-up needs a printer-side DragonBreath address and
is left for a follow-up change.
