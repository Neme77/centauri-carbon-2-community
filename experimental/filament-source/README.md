# Filament source per print

Private work for [#528](https://github.com/Neme77/centauri-carbon-2-community/issues/528), reported by **matefon**.

## Panel

The HTTP event loop tracks a job UUID against a matching, fresh MQTT and UDS print. Read `GET /api/filament-source` to see the last observation. There is no dependency from the controller to the panel. The endpoint never authorizes or inhibits an extrusion. The POST with the same path retains its existing meaning.

An accepted panel start can leave a short-lived diagnostic intent. A display or slicer print without such an intent begins with an unknown source. A channel from a new report while filament usage increases supplies positive evidence for Canvas. Per-job link loss survives a reconnection when the transition was observed. No current tray, an unplugged Canvas, an empty table and a saved preference are individually insufficient to identify an external print. A service restart discards observations. This is intentionally conservative when telemetry is sparse or stale.

## Native request contract

The C API in `handoff.h` is an offline integration contract. It has no hardware access or dependency on the web service. Store one zero-initialized `fs_context` per controller. Serialize events on the print dispatcher, including device notifications. No callback may synthesize a request or open-file identity from a filename, a Unix fd or the time.

| Source | Binding |
|---|---|
| Classic and L4 display | Call `fs_submit` on the originating request. Pass its ticket to `fs_display_ready` after the mode and map result. Use −1 for an absent selection. In the single-print path a reset alone is ambiguous. |
| Slicer through API 1020 | Attach the return value of `fs_submit` to the copy and its continuation. Record the actual map outcome with `fs_slicer_ready`. After the copy, call `fs_forward` with that request identity on the corresponding 11020 continuation. An empty vector that the controller ignored is `FS_EMPTY_NOT_APPLIED`. |
| Internal or direct start | If provenance is missing, use a null handoff. A reset on its own does not prove external feed. |
| VirtualSD | Use `fs_bind` once at successful file selection. Save the resulting execution on that file. Call `fs_after_start` after successful `note_start` and before preparation. A failed operation calls `fs_failed`. File cancellation, error and completion call `fs_finish`. |
| Pause and resume | Keep the generation through `fs_pause` and `fs_after_start`. A reopen creates a new generation even for the same path. A power-loss resume cannot inherit external authority. |
| Canvas | Submit actual link changes with `fs_link_event` and confirmed in-job tray use through `fs_extrusion`. Use `fs_invalidate` on untracked changes, dropped events or competing requests. |
| End of file | Scope `fs_s9_enter` and `fs_s9_leave` around a direct VirtualSD G180 S9. Use `fs_dispatch_cleanup` exclusively at the verified residual cleanup site. Preserve the native return value in every fallback path. |

On this request path, only an explicit external selection with an acknowledged clear, the same request, live file and known continuous link state can return `FS_SKIP_EXTERNAL` once. The existing unload, parking, mesh selection, manual cleaning and all unrelated commands remain under native control.

## Native 02.02.00.03 integration

The [optional native build](native2203/README.md) binds a separate form of evidence to the successful file open in VirtualSD. The sensor controller must already be returning valid external FDS samples. A connected sensor with no filament in it, no active tray, no Canvas link and uninterrupted external reports through the job covers the bypass configuration reported in #528. The private build uses the common file path for display, slicer and panel prints. It never fabricates a GUI or API request token. The live `ENABLE_CANVAS`-only experiment stays excluded.

The current vendor GUI and asynchronous copy protocol lack a verified common request identifier. The native adapter therefore leaves other external configurations on stock behaviour when they lack continuous positive sensor evidence. The standard firmware builder and the signed Panel Update do not install this experimental component.

The two small C programs here exercise the request boundaries with synthetic requests. They can be built independently with a C11 compiler. The new ARM harness separately exercises the native bindings. No printer connection or serial access is involved.
