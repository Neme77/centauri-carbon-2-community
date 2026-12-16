# CC2 Control state fixes handoff

Stage 1 for Orca item 608 is on `fix/cc2-control-state-gates`, based on `origin/develop` at `d8d4a7aa`.

## T1. Extrusion while paused

- The Control page now gives one reason when Extrude or Retract is disabled. A paused hot print shows Paused. A cold idle printer shows its measured nozzle temperature and the 170 C minimum.
- The installed ARM runtime uses separate named pause snapshots and restore moves. Its G-code restore path compensates the E origin for intervening moves. The CC2 Control script saves its own named state, but Resume also runs native purge and abnormal-filament handling. The read-only inspection cannot establish that manual extrusion during every settled pause, especially alert 1220, is safe for Resume. The backend retains the pause gate and the idle 170 C minimum.
- See `src/control.c`, `web-src/src/pages/control.tsx` and `web-src/preview/test-control-interactions.mjs`. The C and browser tests cover pause, cold idle and the boundary at 170 C. Hardware qualification would need a controlled pause and Resume with the affected firmware and Canvas configuration.

## T2. Native stopping state

- The native log records `print_stats.state=cancelled` when `VirtualSD::do_cancel` begins. The display then receives machine sub-status `2503` for the running stop routine. About six seconds later it receives `2504`, followed by Idle with sub-status zero. Disassembly of `PrintStats::get_status` confirmed the UDS field `print_stats.machine_sub_status`. The available telemetry shows the native routine completed in this incident. A display that remains on Stopping after the runtime returns to Idle has no distinct signal in those status fields.
- CC2 Control uses the UDS stopping code and the MQTT equivalent. It reports Stopping through `/api/printer` and holds the idle motion gates through the native routine, including an interruption of direct telemetry. The latch clears on a newer terminal sub-status (0 or 2504), MQTT Printing with an explicit non-Stopping sub-status, or a native printing, paused or standby report with an explicit non-Stopping sub-status. A terminal initial snapshot after reconnect can clear a stop from the previous native connection.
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

## Stage 2

### T1. Dump snapped filament

- Control has a confirmed Dump snapped filament action, live completed millimetres, a stop reason and Cancel. The backend reuses the manual extrude script at 300 mm/min, waits for native M400 completion and queries the head sensor after each 10 mm step. It stops at 300 mm total or gives the cleared filament up to a 3 mm final push within that cap. Cancel allows an accepted step to finish. The run requires Idle, including the native Stopping check, and a nozzle at or above 170 C.
- Key paths are src/dump_filament.h, src/main.c, web-src/src/pages/control.tsx, tests/test_dump_filament.c and web-src/preview/test-control-interactions.mjs. The host harness covered empty readback, the final push, the cap, a cooling nozzle, a non-idle printer, native Stopping, sensor read failure, a rejected step, Cancel and competing mutations. The headless browser covered the shared extrusion gates, confirmation, progress, cancel and success.
- On a real printer, confirm sensor readback and motion completion with a snapped piece after the printer reaches hot Idle. Check that the final push ejects the piece, that Cancel finishes at most the current step, and that Stopping and a cold nozzle prevent further extrusion.

### T2. Custom Console buttons

- The separate Custom card adds, edits and removes named G-code buttons. It stores the ordered list with the printer's UI preferences. Writes use a revision to reject stale edits. Other preference updates and restores preserve the list.
- Running a custom button requires Unlock console and confirmation because it sends user-authored G-code. Each line goes through the existing console command checks. The browser sends the next line only after the current console job reports success. A refusal, lost confirmation, leaving the Console page or relocking before submission stops later lines.
- Key paths are src/custom_buttons.h, src/main.c, src/backup.h, web-src/src/pages/console.tsx, tests/test_custom_buttons.c and web-src/preview/test-custom-console-buttons.mjs. The C harness covered round-trip, stale writes, malformed input and preference preservation. The browser covered add, edit, remove, Unlock console, confirmation, multiline send and stopping after failure. A loopback HTTP check verified shared storage, staleness, preference preservation, service restart and deletion.
- On a real printer, verify the same list is visible in two browsers and survives a service restart. Try a read-only multiline button such as M105 followed by M114 and confirm both reports and refusal behaviour before testing motion commands.

### T3. Validation

- GCC native distribution built with -Werror. TypeScript, Biome, Vite production build, locale coverage, parity and shared-term checks passed. Ten relevant headless Playwright scripts passed, including the new or expanded interaction tests. Axe found no violations within the Control and Console app content at desktop and phone widths in light and dark themes. The standalone test fixture's preview badge is outside the app and triggers a landmark finding.
- Host checks passed 61 of 65 scripts, with three environment-dependent skips and the existing RFID entry point failure. Independent GCC harness checks passed 112 of 114 after rerunning the timing-sensitive USB copy throttle test on its own. The existing RFID lifecycle failure and GCC mesh-test warning remain.
- All validation used host builds, simulated browser state or a loopback backend. Printer installation and physical qualification are pending. The branch has no Stage 2 push.

## Review fix round 1

All nine regressions failed against b4a29627 and passed with the fixes. Native transport cases used local Unix sockets or socketpairs. Browser cases used headless Chromium.

- B1. Drain native telemetry and recheck newer print state, sub-status, temperature and overrides before submitting a queued or partially sent step. Test: newer_native_pause, with native Paused at 165 C and MQTT Idle.
- B2. Record the native stop transition when parsing the frame and retain it across EOF. Test: stop_frame_eof.
- B3. Use effective Idle or Printing for both live Z offset adjustments. Base d8d4a7aa used raw status for both comparisons and had no native Stopping overlay. The branch made Stopping observable but left the raw Printing arm able to authorize movement in that state. Tests: Stopping blocks Z offset adjustment and Stopping blocks Z offset undo in test_control_actions.c.
- B4. Require 100 percent native speed and flow for every dump step. Refuse missing or nonunit readback and discard a queued step if a newer native report changes either factor. Test: reject_nonunit_overrides.
- B5. Require the initiating browser's run token before the first step and renew the lease for 4.5 seconds per heartbeat. Page exit attempts token-scoped cancellation. Tests: owner_heartbeat_expiry and the page-exit scenario in test-control-interactions.mjs.
- B6. Require explicit native sub-status 0 or 2504. Test: reject_unsettled_sub_status, with missing, string, fractional and transitional readbacks.
- B7. Distinguish an incomplete request frame from a sent frame with unknown completion. Keep the mutation gate held after Cancel or timeout until a fresh M400 succeeds. Count only acknowledged moves in pushed_mm. Test: delayed_move_cancel.
- B8. Order explicit stopping and terminal reports across both sources by local receive time. Silence leaves the latch unchanged. Test: stop_report_order, with MQTT stop, silent MQTT updates, and a newer native terminal report.
- B9. Poll each saved Console line with its generation so the production API returns the Console instance. The browser fixture omits the instance on plain GET. Test: test-custom-console-buttons.mjs, with M105 followed by M114.

Validation: GCC native distribution with -Werror, TypeScript, Biome, Vite, locale parity and ten headless browser scripts passed. Host checks finished with 61 passes, three environment-gated skips and the documented RFID entry-point failure. The C harnesses finished with 112 passes and the documented RFID lifecycle and GCC mesh-test failures. The queue test passed when rerun without a competing service on its fixed Panda port. The USB copy timing case passed on rerun. The plate transport retained its previous error return for callers outside the dump loop. Hardware validation is pending. No printer requests were made in this round.

## Review fix round 2

B10-B14 reproduce on 6868526f and pass with this round. All printer and browser interactions used local fixtures.

- B10. Update the stop latch at the point where the native field merge accepts a valid sub-status. An older initial 2503 can fill a missing field. An older terminal snapshot cannot clear a newer explicit stop. Test `initial_stop_snapshot` covers both frame orders, unrelated deltas and a competing MQTT stop.
- B11. Validate the MQTT JSON document and read only a direct numeric, integral `machine_status.sub_status`. Test `strict_mqtt_stop_report` covers nested, malformed, string and fractional values in both stop directions, followed by valid transitions.
- B12. Keep the bounded socket reads. Defer unsent motion when bytes or a partial frame remain, recheck the owner and safety gates, and stop on a disconnect or two-second read deadline. Tests `native_backlog_pause` and `incomplete_native_frame_deadline` cover five roughly 7.9 KB frames followed by Paused at 165 C, and a stalled partial frame.
- B13. Drop the browser owner before sending its scoped Cancel, retain read-only polls and keep observer Cancel available. The `dropped-cancel` Chromium case loses only the Cancel POST. The old build sends three more heartbeats in 5.8 seconds. The fixed build sends zero and continues status polling.
- B14. After three failed M400 barriers, expose recovery and retain the motion gate across an app restart on the same boot. Control allows heaters off, a deliberate fresh M400 check or printer restart. Emergency stop stays available. Tests `persistent_barrier_failure`, `dump_marker_survives_service_restart` and the Chromium `dump-recovery` case cover persistent errors, heater shutdown, a refused motion request, acceptance of the reboot route, and release after a confirmed barrier. Tests use a simulated failed reboot launch and do not reboot the host.

GCC native distribution with -Werror, TypeScript, Biome, Vite, locale checks and ten headless browser scripts passed. The 65 host scripts finished with 61 passes, three environment-gated skips and the documented RFID entry-point failure. The checked-in make test target stopped at the documented RFID lifecycle failure. The independent harness sweep continued and finished with 112 of 114 passing after an isolated USB copy rerun. The documented RFID lifecycle failure and GCC mesh-test warning remain. Clang ASan/UBSan passed the dump, UDS and control action harnesses, including the round 1 regressions. Physical validation is pending. No printer requests were made.

A future simplification would put the bounded loop in a native routine that can evaluate nozzle temperature, filament sensor and print state before each step. It would need an independent owner watchdog plus a completion signal that survives a client disconnect. Validate those primitives on supported firmware before replacing the host loop.

## Review fix round 3

- B15. MQTT status and sub-status come from one validated machine_status object. The resolver accepts a direct object, a method 1002 result on the client's reply topic, or a method 6000 result on the status topic. It rejects duplicate keys, conflicting root and result objects, mismatched envelopes and error replies. Test `mqtt_machine_status_envelopes` covers stop and clear in all four forms, including a clear after a native stop, with a hot nozzle, fresh xyz homing and zero Z offset.
- B16. Fresh MQTT or native printing and paused states block heater shutdown and reboot during dump-only recovery. The backend processes available telemetry and rechecks before launching a queued reboot. A completion check and emergency stop remain available. The marker stores the kernel boot ID so a valid marker from an earlier boot is ignored. An empty legacy marker still holds the gate because its boot is unknown. Tests `dump_recovery_active_job`, `persistent_barrier_failure`, `dump_previous_boot_marker` and `dump_marker_survives_service_restart`.
- B17. An update that exceeds the JSON token budget leaves cached motion telemetry, the stop latch and MQTT freshness intact. Test `mqtt_token_budget` uses a valid status frame with a 640-element sibling array, then checks that a second over-budget frame supplies neither a terminal clear nor a Canvas snapshot.
- B8. A stop report records its native connection, allowing a terminal initial snapshot after reconnect to clear the old native stop even when a temperature-only update arrived first. A competing MQTT stop and a newer same-connection stop still hold the gate. Tests `reconnect_terminal_snapshot` and `initial_stop_snapshot`.

The five new regression cases failed on 010e5ba6. GCC built the native distribution with -Werror. TypeScript, Biome, Vite, locale checks and ten headless browser scripts passed. The host suite had 61 passes and three environment-gated skips after the queue test passed on its own. The C suite had 112 passes after an isolated USB copy rerun. The baseline RFID entry-point and lifecycle failures and GCC mesh-test warning remain. ASan/UBSan covered the changed MQTT, UDS and recovery paths and the control action regressions. All tests used host builds, simulated browser state or local sockets. Printer qualification is pending.

## Review fix round 4

- B18. Only a validated method 1002 reply on Control's own topic completes snapshot discovery. Foreign messages never grant permission and never refresh it. They do not revoke it either. Reconnect clears motion permission until the new session receives its own snapshot. Native active-job reports veto manual extrusion, jogging and homing. Test: `mqtt_foreign_reconnect`, including outgoing MQTT requests and HTTP refusals.
- B19. During dump recovery, recent explicit MQTT job reports and native print-state reports veto heater shutdown and reboot from the start of subscription. The MQTT job timestamps are separate from heartbeat freshness. Test: `dump_recovery_startup_job`, with a restored current-boot marker and each transport starting independently.
- B20. A reboot waits for buffered and queued telemetry and is cancelled if it stays unresolved five seconds past the due time. Heater shutdown is refused while there is a backlog. Test: `dump_recovery_telemetry_backlog`, with a print-start report past the first bounded read and a separate incomplete-frame deadline.
- B21. Rejected telemetry clears motion freshness without discarding display values. A PONG or temperature-only update cannot renew machine-state permission. Test: `mqtt_token_budget`, starting from hot Idle with both extrusion and live Z available.
- C1. The MQTT decoder repairs Latin-1 and raw control bytes in filename values, then validates the complete JSON frame. A failed validation suspends manual motion. Test: `mqtt_legacy_filename`, covering wrapped and direct reports and the JSON returned from a normalized snapshot.
- C2. The owning Control page renews its dump lease while hidden and cancels on exit. Test: the hidden-device-view case in `test-control-interactions.mjs`, with repeated heartbeats and navigation away.
- C3. Unreadable preferences are moved to a recovery copy and the service starts from defaults. Settings and Console display the recovery. Tests: `corrupted_preferences_recovery`, the corrupted-target restore in `test_backup.c`, and the recovery message in `test-custom-console-buttons.mjs`.
- C4. A subsequent explicit active job can clear Stopping, and Pause and Cancel can use a fresh native active report. The T2 description records the exact release conditions. Test: `stop_latch_new_job`, with MQTT and native nonterminal reports after 2503.
- C5. New application backups carry nonempty custom-button lists. A restore replaces the list when present, including an explicit empty list from an earlier backup. Backups with no list preserve local buttons. Test: the preferences export and restore in `test_backup.c`.
- C6. `custom_button_size_limits` checks the eight-button cap, the 48-byte label and 511-byte G-code limits, escaping, the 9500-byte list cap and a request near the HTTP size limit. These limits already passed on 9b433e0d.

The behavioral regressions reproduced on 9b433e0d. GCC built the native distribution with -Werror. The independent C sweep finished with 112 of 114 passing after an isolated USB copy rerun. The documented RFID lifecycle and GCC mesh-test failures remain. The host scripts finished with 61 passes and three environment-gated skips after an isolated queue rerun. The documented RFID entry-point failure remains. The checked-in make test target stopped at the RFID lifecycle failure.

Clang ASan/UBSan passed 15 harnesses. TypeScript, Biome, Vite, locale checks and the ten review browser scripts passed. The optional broader browser smoke returned HTTP 405 at its HTTP 403 assertion on both revisions. All printer behavior was exercised with host fixtures, mock launchers or local sockets. Physical printer qualification remains pending.

## Review fix round 5

- N1. Control page polls and motion requests refresh a stale method 1002 snapshot on Control's own topic at most once every 10 seconds. Motion waits for fresh state and receives a retry reason while the refresh is pending. Foreign replies leave motion freshness alone. Reconnect and rejected telemetry still suspend permission. Test `mqtt_motion_snapshot_refresh` covers an aged snapshot, status deltas, foreign replies, rate limiting and restored Extrude, Home, Move and live Z adjustment. `test-control-interactions.mjs` checks the Control poll requests motion refresh.
- N2. Recovery keeps counting an active job when progress deltas continue a validated MQTT session, even after the explicit job timestamps age out. The startup veto still uses recent explicit job reports. Test `dump_recovery_job_delta` checks both heater shutdown and reboot and verifies that invalidated session data cannot keep an old job active.
- N3. Home restores the preheat target observed in the current session, even when later deltas omit that target. Test `homing_restores_preheat_target` checks Preheat to 200 C followed by Home after the target timestamp ages.
- N4. Export omits empty custom-button lists for compatibility with older versions. Restore preserves the target list when the member is absent and accepts explicit empty lists from earlier backups. Test `backup_omits_default_custom_buttons` covers a whitespace-formatted empty list.
- N5. Recovery archives the original preferences and removes only the invalid button member from otherwise readable preferences. A successful save or restore clears the notice and retains the original as a suffixed recovery copy. Tests `invalid_custom_buttons_keep_preferences`, `corrupted_preferences_recovery`, the damaged-target backup restore and `test-custom-console-buttons.mjs`.

All five C regressions failed on `a636f32d` and passed with the fixes. The GCC native distribution built with `-Werror`. The standalone C sweep passed 112 of 114 after an isolated USB copy rerun. The documented RFID lifecycle assertion and GCC mesh-test compile warning remain. The host suite had 61 passes and three environment-gated skips after an isolated queue rerun. The documented RFID entry-point failure remains. The checked-in make test target stopped at the documented RFID lifecycle assertion. Clang ASan/UBSan passed 14 harnesses and all 19 named filament-dump modes, including earlier regressions. TypeScript, Biome, Vite and locale checks passed.

The full headless browser sweep finished with 134 of 135 passing after isolated reruns for transient failures. `test-browser.mjs` receives HTTP 405 where it expects 403 on both this round and `a636f32d`. B22. `test-screw-status.mjs` hung while waiting for a button its fixture can omit. Querying that optional button once preserves the color assertion when it is present. The script passed with the fix.

Verification used host fixtures, mock launchers and local sockets. Physical printer qualification is pending.

## Review fix round 6

- R3-1. Every UI page requests its own MQTT motion snapshot through the existing printer poll. The backend starts the refresh at 10 seconds, ahead of the 15-second expiry. A motion POST reads both telemetry sources for up to one second before checking freshness, job state and queued telemetry. Tests `mqtt-motion-first-press` and the dashboard Home case in `test-control-interactions.mjs` cover proactive polling and single-request Home, Extrude, Move and live Z.
- R3-2. Dump recovery keeps the job veto while cached MQTT status or print state shows a job with an expired session. Heater shutdown and reboot trigger the existing rate-limited own snapshot request. The delayed reboot rechecks the veto. Tests `dump-recovery-job-rejected-frame` and `dump-recovery-job-quiet-gap` cover rejection, a 16-second pause in status traffic, request rate limiting and clearance on an idle snapshot.
- R3-3. Rejected telemetry clears the motion snapshot timestamp. A status or temperature delta cannot restore motion without a validated own 1002. Test `mqtt-token-budget` verifies Home and Extrude stay blocked after the deltas and recover on the snapshot.
- R3-4. `mqtt-motion-snapshot-refresh` ages only the snapshot and drains a 20 KB foreign reply before checking Extrude and other motion. `dump-recovery-job-delta` ages the job-session timestamp before the progress delta and again afterward. Removing the snapshot age check, removing delta renewal or reintroducing foreign drain invalidation each fails the relevant assertion. Disabling the POST wait also fails the first-press test.

The round 6 behavior regressions failed on `c87f4b50`. The GCC native distribution built with `-Werror`. The C sweep passed 112 of 114 after an isolated USB copy rerun. The documented RFID lifecycle assertion and GCC mesh-test compile warning remain. The Make test target stopped at the RFID lifecycle assertion. The standalone host sweep passed 61 cases, skipped three environment-gated cases and retained the documented RFID entry-point failure after an isolated queue rerun. ASan/UBSan passed 15 harnesses and all 22 named dump modes. TypeScript, Biome, Vite and locale checks passed.

The full headless browser sweep finished with 134 of 135 passing after isolated reruns. The shared Vite watcher caused page reloads during the parallel sweep. The documented test-browser.mjs baseline returns HTTP 405 at the 403 assertion on both revisions.

Verification used headless Chromium, host fixtures and local sockets. Printer qualification is pending.
