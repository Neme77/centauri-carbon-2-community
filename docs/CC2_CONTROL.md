# CC2 Control

CC2 Control is the lightweight local control platform for the Centauri Carbon 2 Community Firmware. It runs directly on the printer and serves a local web interface on TCP port **8081**. Historically, Community Firmware V4.2 shipped CC2 Control 1.1.30; the complete **V4.4.1 firmware** includes CC2 Control **1.2.10** and its signed application updater. Compatible V4.4/V4.4.1 installations can receive newer application-only updates without replacing printer firmware. See the [project README](../README.md) and [changelog](../CHANGELOG.md) for the current application release and firmware compatibility.

Open:

```text
http://PRINTER-IP:8081
```

The same interface can be used inside the **OrcaSlicer Device tab**.

A clean installation starts with a browser configurator that requests the printer LAN access code. Credentials remain on the printer.

After firmware installation, wait for hardware initialisation before entering the LAN access code. First-run registration realigns CC2 Control, MQTT and Canvas services automatically; an additional manual power cycle is not needed.

## Dashboard and protected controls

The dashboard combines the live camera, print state and progress, temperatures, browser-rendered thermal history, fan speeds, position, hardware state, memory, uptime, load and MQTT status.

Protected actions include jogging and homing, live Z-offset adjustment, temperature and fan targets, pause/resume/cancel, light, speed, flow, extrusion, motors, heaters and emergency stop. State checks reject inappropriate actions while the printer is busy.

## Calibrations

Choose **Calibrations** in the sidebar. The page was introduced by Jiří (@HeiderakCZ) in #549.

- **Tools** holds Input Shaper, hotend and bed PID, the load cell and Rotation Distance. Use the load cell card for readings, diagnostics, tare and guided calibration. Open the calculator on the Rotation Distance card to compare measured and requested extrusion before applying a temporary value or saving it. The dashboard shortcuts bring the requested tool or PID field into view without sending a command.
- **Nozzle expansion** holds the optional thermal expansion calibration. Existing bookmarks for `#bed/nozzle` and `#bed/cell` take you to the nozzle and load cell tools respectively.
- **Advanced** holds **Reset and restore** for native calibration groups. Start with a cold, idle printer and unmount the plate. The link to **Build plates & nozzles** opens the library, where its separate library reset stays. Review the warnings and verify with the LAN code before selecting groups. Repeat the affected calibrations before printing.

Calibration controls still require fresh telemetry and an idle printer. If any axis still needs homing, clear the bed and select **Home All** in the Input Shaper header. On narrow screens look for the house icon. Confirm homing, then wait for the printer to report X, Y and Z homed and return to idle. Select **Calibrate vibrations** and confirm separately. This shortcut uses the printer’s default homing order. Let the heaters cool before load cell calibration. Confirmations, the separate PID save step and printer-side limits still apply.

## Bed Levelling workflow

CC2 Control retains the unified Bed Mesh, saved Side A / Side B profiles, active mesh state and four-screw measurement under one **Bed Levelling** workflow.

**Build Plates** maintains named plate profiles with Side A / Side B association, saved mesh measurements at different bed temperatures, and per-plate Z offsets. You can create a profile **before its first calibration** and optionally import an already stored side mesh. A saved measurement may be selected by plate, side and temperature; **Mount and activate** requires confirmation of the physically installed plate. CC2 Control verifies the actual active mesh profile, matrix and bounds before reporting success. If the side-slot profile must be rewritten, a separate confirmation requests a printer restart. Simply viewing a saved mesh or selecting a graph does **not** activate it on the printer.

The plate Z offset is applied on top of the printer's own plate offset and again after every restart. When nozzle profiles are configured, the selected nozzle's Z correction is also applied. Tune the plate offset with Live Z Offset in CC2 Control rather than on the printer screen: the screen's Z offset setting does not know the plate offset, and its first press can replace it. See [the plate/API details](../cc2-control/docs/API.md) for the exact behaviour.

**Bed alignment** (the **Bed alignment** tab of **Bed Levelling**, next to Mesh & Saved Profiles, Simple screw tilt and Build plates & nozzles) measures the four bed screws and tells how far to turn each one. Step 1 chooses one of two ways of measuring, and beside them the tick **With mesh**, which works with both ways and is kept in the browser:

- **Quick**: the four screw points (home all axes, heat the bed, clean the nozzle, probe, both heaters off afterwards), or one screw again together with front left as the reference. "2× 3 probes" probes every point twice and shows the average.
- **With session**: **Start session** homes all axes (`G28`), preheats the bed and cleans the nozzle like the quick measurement, then probes the four screws and switches the nozzle off, leaving the bed at the chosen target. After that each corner can be measured again with one click (`G28 Z` only, after a 30 s settle) and **Measure again** repeats the sweep without a full re-home; both stay disabled until X and Y are homed. The session ends after 10 minutes without an action (the time does not run while a measurement runs), when **End session** is pressed or when the printer leaves idle, and the heaters are switched off then; a print start or a bed mesh calibration also ends it and takes the heaters over. While it runs, a bar on every page shows the bed target and the time left, and the status field of the header reads **Levelling**.
- **With mesh** ticked: the basis is a saved mesh of the plate library, the temporary mesh or the printer's active mesh, and the evaluation of the quick measurement and of every measurement of a session takes the plate shape of that mesh off (in a session at the start, after a corner measured again and after **Measure again**). The start of the chosen way is offered once a mesh is chosen. The active mesh is a basis also without any plate: its plate, temperature and nozzle are not known, so the bed temperature is chosen from a material or typed in, and a mesh that does not reach the four screws (such as an adaptive mesh of a print) is not compared. The printer unloads its active mesh during a screw measurement (measured on a CC2), so the page copies it when a measurement starts and evaluates with that copy until the next measurement, also after a reload. On **Mesh & Saved Profiles**, “Active mesh” then says that the printer has no mesh loaded and that the next print loads the mesh of its plate side again. **Measure a new mesh** measures one new mesh for a plate, only as a temporary mesh (the plate's stored mesh stays; the temporary mesh is lost when CC2 Control restarts or another mesh has been probed, while a calibration that is stopped or fails before the end of its probing keeps it), and then starts the chosen way by itself, the quick measurement or the session, without a hold time and, directly after the mesh, without cleaning the nozzle again; without any mesh it is the only start. After turning, only the screws are measured again. As long as the latest measurement has every corner within the tolerance, the page asks whether to measure the final mesh, which replaces the stored one and ends an open session; the question stays after another page or a reload. Until then the mesh shown is calculated from the screw measurement and marked as not measured, and once the screws were turned the page warns that the stored mesh no longer fits the bed.
- **With mesh** not ticked: the basis is only a bed temperature, from a material profile of CC2 Control or typed in (30 to 110 °C), and nothing about a mesh is shown.

The hold time of step 1 (the same setting as in the Mesh tab, 0 to 60 minutes) goes before every start the user makes outside a session: the quick measurement, one corner measured again quickly, the session start and a new mesh. The printer service heats the bed to the target and holds it for that time before it measures; the question of the start names it, and the hold stands in the field at the top of every page of CC2 Control with the time left and **Stop**. That field also shows a running mesh calibration, the alignment with a new mesh and a screw measurement outside a session. When the mesh of a calibration cannot be read or stored at once after the probing, CC2 Control tries again every 2 s for up to a minute; if it still fails for a plate, a note at the top names the reason and offers **Save the mesh to the plate**.

The screw points are the centres of the four bed screws (X 27.9 and 227.15 mm, Y 25.95 and 225.5 mm), laid out as one rectangle. A running measurement can be cancelled; it stops after the line that is running and lifts the nozzle, when X, Y and Z are homed (the printer service accepted the lift with unhomed axes when measured, so it is left out then; the heaters and the restore of the state always go out). A cancelled quick measurement switches both heaters off, and so does a cancelled session start, which also ends the session; a cancelled later measurement of a session leaves the session running with its bed target. A bed more than 2.5 K above the target is cooled first.

Step 2 shows the measured heights (in microns, or millimetres on choice), the difference of each corner to front left and the turn of each screw, in the units degrees, clicks of the [Click Tool](https://www.printables.com/model/1923188-centauri-carbon-2-click-tool) (72 clicks per turn, 5° each; a printable tool, a working first version that is not final), fractions of a turn, or a clock face in minutes or in hours, in the mode Auto (a turn that can be set by hand, with the rest named) or Exact. A corner within ±20 µm counts as within tolerance; the smaller adjustment that is still possible is shown. A guarded **Optimized reference adjustment** suggestion may be shown when it reduces the largest required correction and remains inside the protected movement range. The suggestion is advisory only; CC2 Control does not move or turn screws automatically. When a corner the page gave a turn for has hardly moved by the next measurement, its row says to check whether the sleeve turns with the screw. A note appears when the mean of the two rear corners and the mean of the two front corners differ by more than 1 mm, which usually comes from a bed carrier that hangs askew on its Z axes and not from the screws.

While a screw measurement or a mesh calibration runs, step 2 keeps the values of the last measurement, dimmed, under the line "A measurement is running. The values below are from the last measurement."; **With mesh** and the choice of the basis are locked while a session is active or a screw measurement runs (the basis of a session is fixed when it starts) and free again afterwards. When only single corners were measured again since the last four-corner measurement, a note names them and says that the page cannot check whether all four values still fit together. Every measurement waits 30 s once before it probes, whether it measures one corner or four.

With a mesh, a plane is fitted through every point of the mesh. What remains (mesh minus plane) is the **plate shape**, shown as a heat map with its range, RMS and a name (dome, bowl, saddle, nearly flat or irregular); the screws cannot change it. Its value at each screw is taken off the four probes, and the tilt in X and Y over a span of 240 mm and the turns are calculated from what is left. The top view switches between the screws, the 3D and 2D views of the Mesh tab and a plate map. A plate shape above 0.3 mm gets a note that neither ends nor blocks the alignment. The page also warns when the mesh was measured at another bed temperature than the screw points, belongs to another plate than the mounted one, was measured with another nozzle than the selected one, or differs from the four probes by a twist above 0.05 mm. A mesh older than 30 days or with more than 10 prints since its measurement is still offered, with a note. These limits are estimates. The analysis is read-only and sends nothing to the printer. The earlier sessions and quick measurements stand in a table below the steps and can be exported.

The screw is the CC2's own M4 screw (0.7 mm per turn; clockwise seen from below raises the corner). With **Screw pitch and alignment settings** enabled under Settings → Integrations → Experimental integrations, the pitch (0.3 to 1.5 mm per turn), the tilt span, the shape-warning and nearly-flat limits, the screw positions and the row order of the mesh can be changed; the values are kept in the browser. See [the API details](../cc2-control/docs/API.md). **Measure a new mesh** with the way **With session** has not been validated on a printer yet.

## Quick Actions and global Emergency Stop

The dashboard now provides operational Quick Actions for Home All, All Heaters Off, Fans Off and Motors Off.

A global Emergency Stop remains accessible from every page and requires a deliberate one-second press-and-hold before execution.

## Idle motor release

The CC2 firmware's `idle_timeout` only switches the heaters off; unlike stock Klipper it never releases the steppers. After homing, calibration or jogging they stay energised, and the mainboard fan (`controller_fan board_cooling_fan`, which runs while any stepper is enabled) keeps spinning indefinitely although the part, auxiliary and chamber fans read 0 %. On V4.2-R5 the fan was still at 100 % (about 6 700 rpm) half an hour after a Bed Mesh calibration, and `M84` stopped it at once.

CC2 Control therefore sends `M84` once the printer has stood Idle for ten minutes with both heater targets at zero, no movement and no console command running, like Klipper's default `idle_timeout`. Printing, a paused print, any other machine state or stale telemetry restarts the wait, and the release is sent once per stationary period. Afterwards the axes must be homed again before manual moves.

## Settings and themes

Settings are organised into **Connection, Integrations, Appearance, About and Updates** tabs. The Updates tab checks a signed compatibility catalog and requires separate confirmation to download and install an application update; it does not update the printer firmware.

CC2 Control provides six themes (Dark, Light, Dracula, Nord, Monokai and Solarized Light). Saved appearance preferences are stored on the printer and shared between browsers, including the OrcaSlicer Device view.

## OrcaSlicer Device integration

For the step-by-step connection settings and filament-sync workflow, read [OrcaSlicer and Canvas sync](ORCASLICER.md) ([Italiano](ORCASLICER.it.md)).

CC2 Control can be loaded directly in OrcaSlicer as the printer Device page. V4.2 supports the same dashboard and control UI there, together with the upload and print workflow.

For Canvas prints, the spool-selection popup can also appear inside the OrcaSlicer Device view without requiring a manual refresh.

Uploads never overwrite a file. When OrcaSlicer sends a name that already exists, for example after re-slicing the same model, CC2 Control saves the upload as `name (1).gcode`, then `name (2).gcode` and so on, up to 99 copies. An upload-and-print then confirms that copy. Browser uploads still refuse an existing name, so the operator can choose another one.

## LAN access-code revalidation

If the LAN access code is changed on the printer, open **Settings → Connection**, enter the replacement code and select **Change / Revalidate**. CC2 Control writes the new credential atomically and restarts only its own service so MQTT, Canvas and snapshot state can be established again without rebooting or power-cycling the printer.

The SSH restart and configuration-reset commands documented in [Installation](INSTALL.md) remain available as recovery fallbacks.

## OrcaSlicer Canvas filament synchronization

CC2 Control adds optional support for OrcaSlicer's **Moonraker** printer agent filament synchronization. The read-only endpoints on port `8081` are:

```text
GET /server/info
GET /server/database/item?namespace=lane_data
```

The lane-data response is built from the cached Canvas snapshot and maps tray ID, material, colour and maximum nozzle temperature into the format expected by OrcaSlicer. The existing Octo/Klipper workflow, Device tab, upload and Canvas print-confirmation flow remain unchanged.

Thanks to **@efiten** for the original proposal, analysis and printer-side validation.

## Four-screw load-cell bed tramming

The screw measurement of **Bed alignment** probes above the four bed screws and reports each point relative to the reference corner, front left. Measurements use the printer load-cell probe and remain isolated from the stored Bed Mesh.

The quick measurement and the session require the printer to be idle. The session homes with `G28` at its start (only with `G28 Z` directly after a bed mesh) and with `G28 Z` on each later measurement. Neither path runs `SAVE_CONFIG`.

## Bed Mesh 2D and 3D

The Bed Mesh view displays the printer's full 11×11 mesh with minimum, maximum, range, average, a 2D value map and an interactive 3D surface.

Screw-measurement results are captured separately and cannot replace valid mesh geometry. When the view shows a saved measurement of the plate library that is older than the last screw measurement, it warns that the mesh may no longer show the bed as it is.

## Nozzle thermal expansion

The printer homes and probes the bed with the nozzle at 140 °C, then heats it for printing. The nozzle grows as it heats, and the firmware's `[z_compensation]` raises Z by that growth on every move, from a table probed every 10 °C. The factory table ends at 250 °C. At and beyond either end of the table the firmware applies a constant (its slope × 140 °C, about 0.10 mm) instead of the measured growth, so materials printed above 250 °C get the wrong correction and need a different Z offset than the rest.

**Calibrations → Nozzle expansion** measures the table for the nozzle fitted now with the firmware's own `NOZZLE_TEMP_CALIBRATE`: the bed stays cold, the nozzle steps from the start to the end temperature, holds a minute at each step and probes the bed centre five times. The default 130–330 °C in 10 °C steps takes about an hour and keeps both the 140 °C reference and printing temperatures up to 320 °C inside the table; starts above 135 °C are refused for that reason. Unload the filament, clean the nozzle and use a clear plate first. The run is started with the LAN code, blocks other printer operations, and the header's Emergency stop interrupts it.

When the run ends the nozzle is switched off, and CC2 Control waits for the printer to confirm it; the page stays locked until then. The table is saved with SAVE_CONFIG and kept only when it is plausible (0.2–2 µm per °C, readings close to a straight line, no step downwards); otherwise the previous table is put back. A saved table applies after a printer restart, which the page offers. **Use factory table** removes it again, also from the next restart.

SAVE_CONFIG writes the settings the printer loaded when it started, plus its own changes, over `autosave.cfg`. So a run is refused while another saved change (a Canvas pull-back, a plate mount, a table) is still waiting for a restart, and after a run that was not kept the page asks for a restart: until then the printer still holds that measurement, and saving anything on its screen would write it back.
The chart compares the factory and saved tables relative to 140 °C.

## Object exclusion

For labelled multi-object G-code, CC2 Control displays detected print objects and can send Klipper `EXCLUDE_OBJECT` for a selected component.

The action is protected by confirmation and is irreversible for the current print. Availability depends on object labels being present in the sliced G-code.

The Job page asks for objects only while a print is active. The excluded and current objects come from the UDS telemetry subscription. The object list is asked once per job; an empty list is asked again after a growing delay, because objects are defined only when the G-code starts. The printer's firmware keeps every request on its local socket in memory, so this route must not query it on every poll (see [UDS telemetry](UDS_TELEMETRY.md)).

## Protected expert console

The console is protected by an explicit unlock/confirmation workflow and is blocked while printing.

The backend enforces additional safeguards:

- `G28` is allowed before homing
- `G0/G1` movement is rejected until X/Y/Z are homed
- `G90/G91` mode is tracked
- motion bounds are checked
- low-level movement and stepper-bypass commands are blocked

Klipper remains the final authority for command execution.

> Expert commands can move hardware, heat components or damage the printer. Review every command before sending it.

## Panda / Moonraker-like bridge

CC2 Control exposes a limited Moonraker-compatible service on TCP port **7125** for integrations such as BTT Panda Breath.

Useful checks:

```sh
wget -qO- http://127.0.0.1:7125/server/info
wget -qO- http://127.0.0.1:7125/printer/info
wget -qO- http://127.0.0.1:7125/printer/objects/list
```

The bridge also exposes object queries and WebSocket compatibility required by supported clients.

`print_stats` includes the current file name, and `server.files.metadata` (WebSocket method, or `GET /server/files/metadata?filename=NAME`) returns the slicer's `filament_type` list and per-filament `filament_used_mm` for a file in the printer's internal G-code folder. Chamber heaters use them to choose a temperature for the material being printed. For example, DragonBreath firmware in **AUTO** looks the material up in its **Filament zones** table: set its control source to Klipper/Moonraker with the printer's address and port 7125. Only plain file names in the internal folder are read; USB files and paths return 404.

**Settings → Integrations → Panda Breath page** (off by default) adds a menu page that embeds the Panda Breath's own web page in a sandboxed frame. The address defaults to `pandabreath.local`, the stock firmware's mDNS name. The **DragonBreath firmware** switch renames the page to DragonBreath and changes the default address to `dragonbreath.local`; an address entered by hand (for example an IP address) is kept. CC2 Control does not contact the device: the browser loads the page directly, so it must be on the Panda Breath's network. All settings are stored in the browser. The contributor tested the embedded page with both stock BTT and DragonBreath firmware. Installation of this integrated CC2 Control build on a printer remains to be validated.

## Canvas, material presets and G-code library

CC2 Control supports native four-slot ELEGOO Canvas discovery and protected load, unload, material-editing and spool-mapping workflows.

User-defined material presets are stored under `/opt/usr/cc2-control`.

**Canvas → Canvas controls → Auto refill** shows and changes the Canvas setting that continues a print from another slot holding the same filament when a spool runs out (vendor method 2004). The switch appears only after the printer has reported the setting, and it changes only when the printer reports the new value.

**Canvas → Canvas controls → Pull-back after cut** sets how far the Canvas pulls a filament back after cutting it (`[canvas_dev] unload_fila_dist`, 60–350 mm). Raise it when the tip parks inside a shared tube or an aftermarket 4-in-1 adapter. The value is stored as an override in the printer's `autosave.cfg`, so the vendor configuration is not edited, and **Use printer default** removes it. The printer reads it when it starts, so after saving CC2 Control offers to restart the printer (idle only, about a minute and a half); otherwise it applies at the next restart. On a printer running the program with the firmware's limit raised to 1000 mm (issue #172), CC2 Control recognises it by its exact fingerprint and accepts up to 1000 mm, with a note on the page. Set 350 mm or less before the printer goes back to a stock program, which refuses to start with a larger value.

**Files** opens at the root of **Internal memory**. Select **USB drive** at the top to browse that storage. Open a folder to see its contents, and use the path above the list or the up arrow to go back. Search includes files in the current folder and its subfolders. Folders appear when they contain listed G-code files. **Upload File** shows the current drive and folder as its destination. The confirmation dialog shows the same path and the transfer keeps that destination if you browse elsewhere.

USB jobs are validated and imported before the printer's native print-start workflow is used. Each G-code row shows its embedded thumbnail when available, using the same shared cache as Queue and History. The browser requests pictures for the file rows on screen.

The print dialog starts each tool of a Canvas print on the one slot that holds the file's filament: the same material (the slot's type, or its name when it reports no type) and colour, in a slot that is not reported empty. When no slot or more than one slot holds it, or the file states no material or colour, the tool stays unset. The operator can choose another slot, and nothing starts until **Start print** or **Add to queue** is pressed.

## Spools

**Spools** keeps a filament inventory and knows which spool sits in which Canvas slot or on the external spool holder. It is off until **Turn on spool tracking** is pressed on that page; the inventory can be edited either way.

- While printing, each spool is charged with the filament the printer actually extrudes from its slot, as the printer service reports it, including purges between colours and prints that are cancelled or fail. Slicer estimates are not used for the count.
- Inserting filament into a slot, or changing a slot's filament on the printer screen, opens **Which spool is it?** on every open page: a spool from the inventory, a new one with the filament the printer reports, or no spool. It suggests the spool that was there and the spools whose maker, material and colour match what is set for the slot on the printer; every other spool is one click away, grouped as in the inventory and searchable. Filament put back after even a few seconds asks again, as another spool can go in that fast. The question can wait: what the slot extrudes meanwhile is charged to the spool chosen later. After choosing a material and colour on the Canvas page, the same question follows. Choosing a spool whose filament differs from the slot's can also write the spool's maker, product line and colour to the slot; so can a slot that holds filament but reports neither type nor colour (the exclamation mark on the printer's screen). When nothing is written, the dialog says why: what the slot reports already matches the spool, no material setting matches the spool's material, or the printer is busy.
- A spool that runs out while printing is set to zero once the printer moves on; a spool taken out of the printer goes back to storage with its remaining weight.
- **Weigh** corrects a spool: the scale reading minus its empty spool weight, or the filament left. Each spool keeps a history of prints, run-outs and corrections, and warns when it falls below its warning level.
- The inventory is grouped by manufacturer, then by kind (the material as entered, such as PLA Matte or PETG) and colour. Manufacturers with fewer than three spools share **Other**. Identical spools form one row with their count, fill levels, slots and total weight; opening the row lists them, opened spools first, emptiest first. A colour is marked as running low only when all its spools together fall below the warning level. **Add another like this** copies a spool as a new full one, and the slot question offers identical sealed spools once.
- The print dialog shows the spool each tool would draw from, its remaining weight and, when the file states its filament length, roughly how much the print needs.

The inventory is kept in `spools.json` under `/opt/usr/cc2-control`. The count is only as good as the remaining weight entered for each spool; weigh a spool to correct it. Moves made while a print is paused, such as a manual filament change, are not counted, nor is filament loaded outside a print.

## Print queue

**Queue** holds jobs prepared ahead: a G-code file, the choices of the print dialog (the filament for each tool or the external feed, build plate side, bed calibration or saved mesh, timelapse, measurement and nozzle) and a number of copies. A job is added from the print dialog, which now offers **Start now** or **Add to queue**; the Files page marks files that still have copies queued.

- The page shows the next job with a pre-flight check (file in place, each of the job's filaments and the slot that holds it against the file, the side's saved mesh, the installed nozzle, printer idle and bed temperature) and one **Start print** button: no dialog, every choice was made when the job was added. While a copy prints, the card follows its progress and the start waits; a start the printer never picked up can be cancelled from the card while the printer is idle.
- Each copy is a separate print: the part is removed between copies. By default the next copy waits for the button, on the Queue page, in the Dashboard's **Next in queue** card or in the print-ended notice. **Start the next copy automatically** after a delay exists for a bed that clears itself and is off by default; right before such a start CC2 Control checks that each of the job's filaments is in a Canvas slot and that the slot holds the file's material, and a filament that is in no slot, a slot that differs or one that cannot be checked leaves the copy waiting for the button, with a note.
- A job is bound to filaments, not to Canvas slots. Choosing a slot in the print dialog binds the tool to the filament that slot is labelled with: the material, name and colour on its Canvas label. A copy then prints from whichever slot holds that filament when it starts, so a spool that ran out and was replaced in another slot, or two spools that changed places, need no change to the job. The slots of a start come from a Canvas report that CC2 Control asks for when the start is asked for, not from the one the page shows: a start takes a moment longer, and a spool changed just before it is seen. The job list, the Dashboard card and the print-ended notice show each filament with its colour and the slot it is in now (**PLA · Slot 4**).
- A job can be queued for a filament that is not in the printer at all: with spool tracking on, the print dialog offers the filaments of the spool inventory to a job that goes to the queue (**Another filament**: the brand, then one of its materials, then one of that material's colours), and `POST /api/queue/add` takes any material and colour. The job keeps the material and the colour, which is what a slot's label can say; the brand is only the way to the filament in the inventory. Such a job waits. A job whose filament is in no slot cannot start, by the button or automatically, and says which filament it needs (**not in the printer**); it starts once a slot holds that filament, or once the job is given another one with the palette button next to its filaments, which offers what the four slots hold now and the inventory. CC2 Control knows what a slot holds from its Canvas label only, so set the label when a different filament goes into a slot.
- Copies are counted by CC2 Control on the printer, so the browser can be closed. A stopped or failed copy is not counted and the job stays first with a note. Jobs can be reordered, their copies changed, skipped or removed; finished jobs stay listed until cleared, or are removed automatically.
- Every job in the list shows the picture the slicer embedded in its G-code (a file icon when the file has none). A job is dragged by that picture to another place in the order, with a mouse or a finger; the arrows do the same step by step. A job that prints at the head stays there.

The queue is kept in `print-queue.json` under `/opt/usr/cc2-control`. The printer's own touchscreen takes no part in it: the vendor application cannot be extended, and its print-completed dialog gives CC2 Control no signal.

## Printer sub-states and refusals

Next to the machine state, the dashboard, Job and Control pages and the top bar (on wider screens) show what the printer is doing within it, for example **Printing · Heating bed**, **Printing · Paused** or **Manual homing · Failed**. The meaning of each vendor sub-state code depends on the state, as in ELEGOO's SDK.

Requests CC2 Control sends over MQTT (print start, Canvas auto refill, history, time-lapse rendering) are answered by the printer after the HTTP request has returned. When the printer refuses one, every open page shows the reason once, for example *Print start refused by the printer: the printer is busy (code 1009)*.

## Print history and time-lapse videos

**History** lists the print jobs recorded by the printer, newest first, with start time, duration, result and time-lapse. Opening the page or pressing **Refresh** sends one request (vendor method 1036); nothing polls the printer in the background.

- **Download** streams a rendered time-lapse MP4 from the printer through CC2 Control; the browser never receives the LAN access code.
- **Create video** renders the stored frames of a job into an MP4 (vendor method 1051). It is available only while the printer is Idle, one video at a time, and keeps the printer busy for several minutes.
- The printer records a job by its file name only, and a file of that name may have been replaced since (a USB print copies the stick's file over the internal one of that name). So a job is printed again from here only when its file is known for certain: exactly one file of that name in the G-code library, in either storage and any folder, written no later than the job began (30 s later for a file copied as the job starts). Then the job shows the file's picture and its **Print** button opens the print dialog of the Files page, to start the file again or to add it to the queue. Otherwise the job keeps the file icon and the button stays disabled: the file is gone, several files have the name, or the file was written after the job; the last two are said in the row, so the right file can be printed from Files.

The printer lists its last 50 jobs (about 20 KB on the tested printer); replies larger than 256 KiB would not be loaded.

## Discovery API v1

V4.2 includes a stable system/capability discovery API intended for external integrations. It identifies Community Firmware, CC2 Control, service ports and supported capabilities without exposing the printer access code or other credentials.

## Runtime and health checks

Firmware payload:

```text
/opt/inst/cc2-control
```

Persistent configuration:

```text
/opt/usr/cc2-control
```

Health checks:

```sh
wget -qO- http://127.0.0.1:8081/api/health
wget -qO- http://127.0.0.1:8081/api/setup
wget -qO- http://127.0.0.1:8081/api/canvas
```

A healthy updated system reports the installed CC2 Control version and reaches healthy MQTT/snapshot state after setup.

## Acknowledgements

Thanks to **Barry Green** for extensive remote hardware testing and feedback during the CC2 Control development cycle.

### Timelapse selection and history deletion

Select **Enable timelapse** in the print popup for each job that should record frames.
After completion, use **Create video** in History if the printer reports unrendered frames,
then **Download** when the MP4 is ready. Saved-mesh and calibrated starts both send an explicit
recording choice; this build is intended for printer validation of both paths.

History offers confirmed deletion of one completed/stopped record or all completed/stopped records
in the loaded list (the printer currently returns its last 50 jobs). Refresh first if the cached list
is older than one minute. Deletion is unavailable during printing or video generation. It removes
history records, not G-code or video files; download any video you want before deleting its record.

Starting live camera view in another CC2 Control tab/device hands it over on the previous page's next
printer-state poll. **Watch here** takes it back explicitly. The camera window follows the same rule.
Failed ownership requests leave streaming stopped. Direct Elegoo clients remain independent.

If the MJPEG stream freezes, follow the [read-only camera diagnostic guide](CAMERA_DIAGNOSTICS.md)
before restarting processes or changing printer/network settings. The documented
vendor `ai_camera` investigation is distinct from the CC2 Control viewer's ownership behavior.


Nozzle expansion is disabled by default. Enable its dedicated switch in Settings → Integrations → Experimental integrations before starting a run or restoring the factory table. Existing experiment choices migrate without opting into this feature; enabling its controls starts no heating or motion. Recovery and a pending table restart remain accessible when opted out.


### Nozzle temperature targets

On the supported Centauri Carbon 2 firmware family, manual nozzle targets and
preheat profiles accept 0–350 °C, matching the native touchscreen. This is a
command/input limit, not a change to the native heater configuration, sensor
limits or thermal shutdown protections. The hotend PID calibration retains its
separately qualified 150–300 °C range. A material's recommended temperatures are
not changed by this supported hardware range.

Manual homing restores a previously valid nozzle target up to 350 °C after the
native homing sequence. Merely opening the panel or saving/selecting a preheat
profile does not start heating; applying a target is a separate action.
