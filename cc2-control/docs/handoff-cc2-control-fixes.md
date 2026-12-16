# CC2 Control state fixes handoff

Stage 1 for Orca item 608 is on `fix/cc2-control-state-gates`, based on `origin/develop` at `d8d4a7aa`.

## T1. Extrusion while paused

- The Control page now gives one reason when Extrude or Retract is disabled. A paused hot print shows Paused. A cold idle printer shows its measured nozzle temperature and the 170 C minimum.
- The installed ARM runtime uses separate named pause snapshots and restore moves. Its G-code restore path compensates the E origin for intervening moves. The CC2 Control script saves its own named state, but Resume also runs native purge and abnormal-filament handling. The read-only inspection cannot establish that manual extrusion during every settled pause, especially alert 1220, is safe for Resume. The backend retains the pause gate and the idle 170 C minimum.
- See `src/control.c`, `web-src/src/pages/control.tsx` and `web-src/preview/test-control-interactions.mjs`. The C and browser tests cover pause, cold idle and the boundary at 170 C. Hardware qualification would need a controlled pause and Resume with the affected firmware and Canvas configuration.

## T2. Native stopping state

- The native log records `print_stats.state=cancelled` when `VirtualSD::do_cancel` begins. The display then receives machine sub-status `2503` for the running stop routine. About six seconds later it receives `2504`, followed by Idle with sub-status zero. Disassembly of `PrintStats::get_status` confirmed the UDS field `print_stats.machine_sub_status`. The available telemetry shows the native routine completed in this incident. A display that remains on Stopping after the runtime returns to Idle has no distinct signal in those status fields.
- CC2 Control uses the UDS stopping code and the MQTT equivalent. It reports Stopping through `/api/printer` and holds the idle motion gates through the native routine, including an interruption of direct telemetry. The code releases the native gate when a valid sub-status arrives after Stopping.
- See `src/uds.c`, `src/mqtt.h`, `src/main.c` and `web-src/src/lib/state.ts`. A fake UDS peer plus real local HTTP backend verified that Stopping appears and clears. The motion harness and browser verified the disabled buttons. A real-printer cancellation trace is still pending on a build approved for installation.

## T3. Canvas Load and Unload

- `src/uds.c` supplies direct `canvas_dev.active_cid` and the head filament sensor. `src/canvas_state.h` reports `unassigned_head` only when the sensor detects filament and the active channel is `-1`. Native channel assignment comes from a completed Canvas feed. Selecting a row in the browser supplies no physical source information.
- A fresh read from the idle printer showed active tray `-1`, an empty head and Load enabled for all four present trays. Unload is enabled only after a tray is confirmed loaded and assigned to the head. A sensor reading alone cannot choose a tray or distinguish external filament. The existing explicit recovery Load covers the unassigned Canvas case for known present slots and requires confirmation.
- The policy was retained and documented in `docs/API.md`. The Canvas C and browser tests cover an empty head, loaded slots and recovery. An approved hardware check would confirm the active channel changes on real Load and clears on Unload.

## T4. Camera path

- HTTPS pages use same-origin `/camera/` by default. The existing reverse proxy location can forward it to the camera root on port 8080 and can drop the HTML rewrite. A direct HTTP page still defaults to port 8080.
- Settings > Appearance > Camera URL stores an override in this browser. A user can supply a same-origin path or an absolute camera URL. This reuses the existing stream and avoids running a second streaming relay on the printer. The override applies to live view and snapshots.
- See `web-src/src/lib/state.ts`, `web-src/src/pages/settings.tsx` and `web-src/preview/test-camera-url.mjs`. Headless Chromium verified the HTTP and HTTPS defaults, override, snapshot and reset with a simulated camera. The live-view browser suite verified stream ownership and cleanup. The deployed NPM route still needs a hardware check.

## Checks and next stage

- The native host distribution built with GCC and `-Werror`. TypeScript, Biome, the production Vite build, locale parity and the focused browser and C tests passed.
- The independent host suite ran 66 scripts. Two RFID entry points also fail on the baseline, and three environment-gated tests skipped. Independent C harness runs passed 110 of 112 after individual reruns for USB copy priority and the UDS diagnostic fix. The remaining harness failures also reproduce on the baseline: RFID lifecycle and GCC's mesh test uninitialized-pointer warning.
- Printer access was read-only. The branch is local. Stage 2 starts on this branch with a fresh worker for custom console buttons and a snapped-filament dump button.
