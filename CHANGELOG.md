# Changelog

All notable user-visible changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Releases are named after the CC2 Control version and, when the complete firmware changes, the Community Firmware version. Signed artifacts and exact checksums are attached to each [GitHub release](https://github.com/Neme77/centauri-carbon-2-community/releases). Installation guides: [English](docs/UPDATE_CC2.md), [Italiano](docs/UPDATE_CC2.it.md). Contributor credits: [docs/CONTRIBUTORS.md](docs/CONTRIBUTORS.md).

## [Unreleased]

### Added

- Control shows the live head filament sensor state and can query the sensor on demand. By **AJIADb9** (#524).

- Control explains when Dump can clear snapped filament. By **AJIADb9** (#524).

- Console has a Custom card for shared G-code buttons saved on the printer. Saved multiline buttons wait for each command to finish. By **AJIADb9** (#524).

- Control can dump snapped filament in bounded steps with live progress and cancellation. The run requires current idle telemetry, 100 percent speed and flow, and a connected Control page. If motion completion cannot be confirmed, Control offers a fresh completion check. Heater shutdown and restart during dump recovery are refused when fresh telemetry shows a printing or paused job. By **AJIADb9** (#524).

- Expose the optional print identifier `job_uuid` on the active job and consumption history in `GET /api/spools`. Older backups remain importable. Suggested by **DooshPastesh** (#517), implemented by **Neme77** with Codex (#518).
- Arm the optional restart control in the top bar for an idle printer. The server checks availability again before accepting the request. Suggested by **DamiBFryta**, implemented by **Neme77** with Codex (#514).
- Review eligible RFID leftovers in Settings → Integrations and confirm archiving a verified marker. The journal and original Canvas backup stay intact. **Neme77** with Codex (#514).

- Add an optional switch in Settings → Integrations for the native nozzle and plate menus on compatible Community 4.5 displays. Adapted from #465 by **Noahwhite2014** in #514. Off by default. Unrecognized display files leave the switch disabled with an explanation.

- Select the original homing sequence or Y → X → Z for manual Home All in Controls. Changing the selection sends no movement. Print startup, calibration, individual axes and shortcuts retain their original behaviour. Requested by **Neme77**, implemented with Codex (#509).

- Identify translucent and transparent spools in CC2 Control with a local optical property. Inventory, spool copies and backups preserve the label. Canvas and material matching keep using RGB. Requested by **Sceletor** in #503, implemented by **Neme77** with Codex (#508).

- Public offline assembly of Community 4.5 / CC2 Control 1.2.32 / SSH on vendor base 02.02.00.03, using an explicit pinned component inventory, reproducible panel publication, a complete output audit and verified signed packaging. Legacy builder defaults remain unchanged. Ported and tested by **Neme77**, preserving the display contributions in #497, #499 and #501 (#505).

- Settings > About shows the firmware the printer runs as its own display shows it: every entry of the display's `versions.json` (base firmware, MCU and the other parts), next to the CC2 Community firmware version; `GET /api/firmware/versions` serves it read-only. Requested by **Neme77**, implemented with Claude Code (#502). Update requirements follow the reported firmware family, preserving the legacy base minimum.

- Browser Appearance studio: custom colour palettes, dashboard layouts and widgets, named profiles, and JSON import/export. Keeps the Classic layout and existing theme/language choices. Browser work by **PaperCompiler** from #454, adapted by **Neme77** (#494); native touchscreen customization remains separate.

- European Portuguese (Português, Portugal) for the web interface, with all 2,100 messages translated and regional browser-language detection. Translation supplied by **Neme77** (#487).

- Experimental long-press pop-ups on the V4.4.4 touchscreen Home: hold the Nozzle card to choose the installed nozzle, or the Build plate card to choose the plate and bed mesh, from the CC2 Control plate library, as native LVGL panels built into an owner-supplied copy of the screen program (`experimental/native-popups`). The payload goes into free space the program already has, so the file layout is unchanged. Implemented and tested on a CC2 by **Noahwhite2014** with Claude Code (#465; replaces #315).

This experimental development feature is excluded from the published 1.2.31 packages.

- Bed Levelling, Simple screw tilt: a to-scale drawing of the bed seen from above, with the four screws numbered 1 to 4 at their real places, is shown from the start; after a measurement it shows a round arrow on every screw to turn (mirrored for CCW, stronger colour for a larger turn) and the turn next to it, and each result tile gets the screw number and the same arrow. Requested by **Neme77**, implemented with Claude Code (#498).

- Bed Levelling: new "Simple screw tilt" tab with **Simple Screw Tilt Calculate**, Klipper's `SCREWS_TILT_CALCULATE` for the four bed screws. One four-corner measurement (the same one as "Measure only (quick)") gives one `adjust CW 01:15` per screw, with Klipper's screw thread table (`CW-M3` to `CCW-M6`, default `CCW-M4` as in COSMOS), the first screw as the base or Klipper's `DIRECTION` (all turns CW or CCW), and the report in Klipper's wording. It sits beside the full Bed alignment tools and changes nothing in them (#493).

### Changed

- Control groups Extrude, Retract and Dump snapped filament in a row that fills the Extruder card and wraps when it runs out of room. By **AJIADb9** (#524).

- Files opens in **Internal memory** and highlights the selected storage. Switch to **USB drive** at the top, open folders, navigate with the breadcrumb, and search within the current folder and its subfolders. Implemented by **Andrew McDaniel** with Codex (#478).
- Files uploads into the folder currently open on Internal memory or USB drive. The upload card and confirmation display the full destination path. Implemented by **Andrew McDaniel** with Codex (#478).
- Print dialog: each tool now starts on the one Canvas slot that holds the G-code's filament (same material and colour, slot not reported empty), so an exact match no longer has to be clicked. No match or two matching slots leave the tool unset as before; the operator still confirms the start and can choose another slot or, for a queued job, another filament. Requested and implemented by **AJIADb9** (#475).

### Fixed

- CC2 Control accepts idle snapshots from Community Firmware 4.4.4 when the printer reports an empty print state. By **AJIADb9** (#524).

- The filament dump heartbeat continues in hidden tabs and OrcaSlicer's embedded device view. Leaving Control ends ownership. By **AJIADb9** (#524).

- CC2 Control archives unreadable UI preferences, preserves valid settings when only the custom buttons are unreadable and shows the recovery until the next successful save. Application backups include nonempty custom Console button lists. By **AJIADb9** (#524).

- CC2 Control keeps motion telemetry current while the UI is open. Dashboard homing, jogging, extrusion and live Z adjustment briefly wait for a fresh snapshot if needed. Emergency stop remains responsive during the wait and prevents the pending move. Homing keeps the current nozzle target. Dump recovery preserves its active-job veto through rejected or missing telemetry and waits for queued telemetry to drain before restarting. Pause and Cancel remain available for a fresh active job after a missed stop update. By **AJIADb9** (#524).

- HTTPS pages use /camera/ by default, and Settings accepts a custom camera URL. Direct HTTP pages still default to port 8080. By **AJIADb9** (#524).

- Control shows Stopping and closes idle and live Z offset motion gates during the native print stop routine, including across dropped telemetry. By **AJIADb9** (#524).

- Control gives the reason extrusion is disabled, including a paused print or the current nozzle temperature when it is below 170 C. By **AJIADb9** (#524).


- Keep the native printer controller running when the optional RFID scan channel fails to start or publish results. Control reports a channel fault and disables capture without rewriting the Canvas journal or flashing the module.
- A restored Canvas journal could retain an activation marker that interfered with native startup. Recognize the verified disabled state and use a separate passive filter for uncertain RFID data. Keep the original .44 for manual recovery and outside automatic OTA discovery. **Neme77** with Codex, with reports in #491 (#514).

- Give print preparation priority over optional G-code scans and load embedded thumbnails on demand. Interrupted reads leave no partial cache entries. Implemented by **Neme77** with Codex (#514).

- Move deleted Spoolman spools out of active stock after two confirmed syncs. Preserve history, loaded slots, pending usage and manual archives. Reported by **DooshPastesh** in #516, implemented by **Neme77** with Codex (#514).

- On first boot, back up and refresh three recognized Community display pairs, including the 1.2.30 pair. Update the three matching Home images. Preserve semi-original displays and unrecognized custom files. Follow-up to #465 and #505 by **Neme77** with Codex (#514).
- Restore saved static Wi-Fi settings without applying a conflicting DHCP lease. Carry forward eligible active 4.4.4 RFID installations using the existing journal and original backup. The migration does not flash Canvas. Implemented by **Neme77** with Codex (#514).
