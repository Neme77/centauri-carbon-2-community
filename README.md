# Centauri Carbon 2 Community Firmware

**[Community 4.5 RC R4.26](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/V4.5-R4.26-RC) · Combo includes CC2 Control 1.2.37 · ELEGOO 02.02.00.03 · SSH**

**Already on R4.26? [Update CC2 Control to 1.2.40](#panel-update-1240)** · [Guida italiana](README.it.md#panel-update-1240)

**One firmware download for both Centauri Carbon 2 models.** The Combo carries two individually signed images. The printer’s updater selects the image for your hardware, including the newer **CC2L with the ST7102 display**.

| Printer | What appears after the update |
| --- | --- |
| **Centauri Carbon 2** · classic | Community touchscreen and CC2 Control. The semi-original style is optional. |
| **Centauri Carbon 2 L** · ST7102 | Original ELEGOO touchscreen and driver with the same CC2 Control in your browser. |

[Discord](https://discord.gg/FGfCaFpm38) · [Facebook](https://www.facebook.com/groups/1658610779139107) · [Support](https://github.com/Neme77/centauri-carbon-2-community/issues) · [Contributors](docs/CONTRIBUTORS.md)

## Downloads

> [!IMPORTANT]
> **Release candidate for Carbon models only.** Centauri 2 and Centauri 2 L without Carbon are excluded. Read the [installation guide](docs/INSTALL_COMBO.md) and check the SHA-256 first. Use the complete Combo through **Offline Update**. The browser’s **Panel Update** accepts panel packages only.

<table>
<tr>
<td width="50%" valign="top">

### Unified firmware

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-R4.26-RC/cc2_02.02.00.03_Community_4_5_R4_26_L9_RC.combo.zip.sig"><img src="docs/images/downloads/combo.svg" alt="Download Unified firmware" width="340"></a>

**Start here for either printer.** Includes CC2 Control 1.2.37. Copy the intact `.combo.zip.sig` to a FAT32 USB drive. Choose **Offline Update** on the printer. [Installation guide](docs/INSTALL_COMBO.md#english) · [Italiano](docs/INSTALL_COMBO.md#italiano)

[SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-R4.26-RC/cc2_02.02.00.03_Community_4_5_R4_26_L9_RC.combo.zip.sig.sha256.txt)

</td>
<td width="50%" valign="top">

### Semi-original display

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-R4.26-RC/CC2-SemiOriginal-Display-4.5-R4.26-1.2.37-RC.zip"><img src="docs/images/downloads/display.svg" alt="Download Semi-original display" width="340"></a>

**Optional, classic CC2 only.** Prefer the ELEGOO layout? Keep the Community controls in a familiar Home screen. Install from a PC after the Combo works. Keep the folder and receipt for Restore. [Instructions](docs/INSTALL_COMBO.md#optional-semi-original-display)

[SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-R4.26-RC/CC2-SemiOriginal-Display-4.5-R4.26-1.2.37-RC.zip.sha256.txt)

</td>
</tr>
<tr>
<td width="50%" valign="top">

### CC2 Assist for Windows

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Assist-7.4.16-RC5/CC2-Assist-V7.4.16-RC5-Windows-x64-R4.26.zip"><img src="docs/images/downloads/assist.svg" alt="Download CC2 Assist for Windows" width="340"></a>

**Separate maintenance tool.** Backups, diagnostics and model-specific recovery. Check the [RC5 compatibility notes](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/CC2-Assist-7.4.16-RC5) before use. A normal Combo installation needs only the USB drive.

[SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Assist-7.4.16-RC5/CC2-Assist-V7.4.16-RC5-Windows-x64-R4.26.zip.sha256.txt)

</td>
<td width="50%" valign="top">

### Builder and source

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-R4.26-RC/CC2-Community-4.5-R4.26-builder.zip"><img src="docs/images/downloads/sources.svg" alt="Download Builder and source" width="340"></a>

**For developers.** [Assembly guide](docs/FIRMWARE_ASSEMBLY.md) · [Control source used for signing](https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-R4.26-RC/CC2-Control-1.2.37-R4.26-source.zip) · [Source checksum](https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-R4.26-RC/CC2-Control-1.2.37-R4.26-source.zip.sha256.txt). Supply the vendor inputs and signing material separately. Builder checksum below.

[SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-R4.26-RC/CC2-Community-4.5-R4.26-builder.zip.sha256.txt)

</td>
</tr>
</table>

[All files and checksums](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/V4.5-R4.26-RC) · [Download the guide in English and Italian](https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-R4.26-RC/CC2-Combo-R4.26-Install-IT-EN.txt) · [Meet the contributors](#built-with-the-community)

> [!WARNING]
> Restore any optional display style to Community with its own kit and receipt before upgrading. Keep your backups. If a Canvas operation is pending or uncertain, stop and retain the journal. **Before returning to ELEGOO printer firmware, restore and verify the original Canvas firmware if you modified it.** Disabling RFID alone leaves the modified firmware installed.

### Panel Update 1.2.40

**For Community 4.5 RC R4.26 with the original CC2 Control 1.2.37.** Choose **one** file for your model. The first update is manual because 1.2.37 cannot tell the models apart in the online catalog. Your firmware, touchscreen, Canvas firmware and saved calibrations stay in place.

| **CC2** · Centauri Carbon 2 | **CC2L** · Centauri Carbon 2 L · ST7102 (L9) |
| :---: | :---: |
| <a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.40-R4.26/CC2_Control_1.2.40_R426_Auto_Panel_Update.cc2update"><img src="docs/images/downloads/panel-cc2.svg" alt="Download CC2 Panel Update 1.2.40" width="340"></a> | <a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.40-R4.26/CC2L_Control_1.2.40_R426_Auto_Panel_Update.cc2update"><img src="docs/images/downloads/panel-cc2l.svg" alt="Download CC2L Panel Update 1.2.40" width="340"></a> |
| [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.40-R4.26/CC2_Control_1.2.40_R426_Auto_Panel_Update.cc2update.sha256.txt) | [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.40-R4.26/CC2L_Control_1.2.40_R426_Auto_Panel_Update.cc2update.sha256.txt) |

**First update from a computer**

1. Save your backups. Let the printer cool down with heaters off, an empty queue and no operations in progress. Pause live view and keep power stable.
2. Check the filename and SHA-256 for your model. Open **CC2 Control → Settings → Updates** in a browser. Check **Installed version** is **1.2.37** and enter your LAN code locally.
3. Expand **Upload a signed package from your computer**, select the `.cc2update` file and confirm **Verify local package**. Use the browser for this step, without a USB drive.
4. Proceed only when **Package verified** appears and **Selected version** is **1.2.40**. Confirm **Install verified update** once. Wait for Control to restart, refresh the page and check the version and model. If the slicer shows the old page, open a fresh private browser window.

If verification fails, stop and keep the message. Private 1.2.38, 1.2.39 and 1.2.40 builds, including FULL539, need a separate upgrade path.

**What’s new**

- **Model detection and bell notifications** for future compatible releases. You choose when to download and install.
- **Canvas RFID** can archive a verified leftover marker in phase 9 while preserving the original backup and journal. Thanks to [ken4157](https://github.com/Neme77/centauri-carbon-2-community/issues/539).
- **Themes and printing** by Jiří ([HeiderakCZ](https://github.com/HeiderakCZ)). Save themes from suggested starting points and optionally preselect bed calibration for every print. Compatible jobs use adaptive mesh. Other jobs replace the saved mesh for that side with a full 11 × 11 mesh.
- **Build plates & nozzles** offers a backed-up reset of the plate library and separate resets for selected native calibrations with conditional undo. Recalibrate affected groups before printing. Thanks to wannabe1st for the feedback.
- **Hungarian** translation updates by [pezso92](https://github.com/pezso92) and shorter Russian labels.

[Release notes and credits](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/CC2-Control-1.2.40-R4.26) · [English guide](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.40-R4.26/Panel-1.2.40-EN.md) · [Guida italiana](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.40-R4.26/Panel-1.2.40-IT.md) · [Checksums](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.40-R4.26/SHA256SUMS.txt)

### Return to the ELEGOO interface · Classic CC2 only

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Clean-C2.1-SSH/CC2_02_02_00_03_CLEAN_SSH_C2_1_REVIEW.zip.sig"><img src="docs/images/downloads/clean.svg" alt="Download Clean C2.1 with SSH for classic CC2 only" width="340"></a>

[Clean C2.1 prerelease and instructions](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/CC2-Clean-C2.1-SSH) · [Guide IT/EN](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Clean-C2.1-SSH/CC2-Clean-C2.1-IT-EN.txt) · [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Clean-C2.1-SSH/CC2_02_02_00_03_CLEAN_SSH_C2_1_REVIEW.zip.sig.sha256.txt)

This optional Community image restores the ELEGOO interface and services on base 02.02.00.03. SSH stays enabled and CC2 Control goes away. User data may remain. Follow the Canvas warning above before using **Offline Update**. The CC2L and non-Carbon models are excluded.

## What’s new in Community 4.5

### Make the dashboard yours

Open **Appearance** in the sidebar, or choose **Settings → Appearance → Open appearance studio**. The studio changes CC2 Control in the browser. The printer’s touchscreen keeps its own look.

| In the studio | What you can do |
| --- | --- |
| **Themes** | Start with a preset such as dark Ember or light Rose. Pick colours or enter hex values, preview the result and check contrast before saving a named palette. |
| **Layouts and widgets** | Keep Classic or create a custom layout. Choose columns, show or hide widgets, resize them and change their order by dragging or using the arrows. |
| **Profiles** | Save different setups for different tasks. For example, put the camera and job progress first for print monitoring, then switch to a layout with temperatures and fans for tuning. |
| **Advanced settings** | Adjust font, text scale, density, spacing, rounded corners and animations. Export a theme or your appearance settings as JSON and import them on another setup. |

Thanks to **PaperCompiler** for the browser customisation work in [#454](https://github.com/Neme77/centauri-carbon-2-community/pull/454) and **Neme77** for integrating it in [#494](https://github.com/Neme77/centauri-carbon-2-community/pull/494).

### Connections and startup

- Set a static Wi-Fi address before native DHCP starts. Control restores missing addresses, routes and routing rules on verified connections. With Wi-Fi selected, an absent USB Ethernet adapter no longer holds up camera startup.
- Switch between LAN and Wi-Fi in either direction. **Confirm** and **Cancel** appear when the network manager is ready for a decision. New settings still need confirmation at the new address. Classic Home shows the selected wired address even with Wi-Fi active.
- After USB Ethernet setup, Control checks the new boot and the printer and camera services before prompting you. You still choose when to enable the adapter. Both models check Ethernet independently of isolated RFID data.

### Controls and the classic touchscreen

- Manual **Z moves of 30 and 50 mm** are available after homing when fresh data confirms the printer is idle and still. The destination must be within the native limits and 0–256 mm.
- Check the printhead sensor, cancel a snapped-filament recovery, share Console shortcuts and choose a live camera URL. HTTPS dashboards default to `/camera/`.
- Restart from Control or from Settings on the classic display with confirmation and state checks. Enable the optional Home menus for nozzle and plate selection. With a paired Panda Breath or Dragon Breath and pop-ups enabled, hold the chamber temperature to open accessory controls. A short tap keeps its usual action.

### Printing, camera and integrations

- The dashboard uses the printer’s current-job percentage while printing or paused and falls back to file progress. Large G-code previews load on demand so printing takes priority.
- Both classic display styles signal the end of a recorded print to the time-lapse service. Control checks the reported video path and size and rejects incomplete downloads.
- Local read-only print events include short replay and explicit gaps for clients such as Home Assistant. See the [API](cc2-control/docs/API.md). Spoolman removes a deleted spool from active stock after two confirmed syncs while preserving history and loaded slots.
- Canvas purge controls **I** (fan command) and **K** (maximum segment length) inherit the printer settings until enabled. Control records filament-source evidence for each job, including jobs started from the display or slicer. **End-of-print purging is unchanged** while [#528](https://github.com/Neme77/centauri-carbon-2-community/issues/528) remains under review.

### Canvas and optional RFID

Supported migrations retain the journal and original backup. Control recognises a valid reactivation after a migrated configuration was restored and disabled. It can archive a verified leftover marker with confirmation. A successful tag read alone does not establish the installed Canvas firmware.

Use **Settings → Integrations** to opt in. Review the material, colour and temperatures before assigning a tag to a slot. External-spool printing remains available. Thanks to **OpenRFID / DnG-Crafts** for the decoder layouts.

### More everyday improvements in CC2 Control

- **Print setup and filament.** With tracking enabled, each Canvas slot shows grams remaining and a bar that turns amber when stock is low. Selected spools stay visible in Ember. Object exclusion follows the current print even when a file name is reused, and requires fresh MQTT status.
- **Several printers, one Spoolman library.** Name each printer in Appearance. Its name appears in the browser tab and page header, travels with backups and can identify the slot in Spoolman. Search by spool ID, sync on demand and see what happened in your language. Optional slot labels follow each spool between Canvas, the external holder and storage.
- **Calibration and diagnostics.** Bed PID tuning can wait up to 30 minutes for the printer to finish. You still choose when to save. The plate menu closes correctly when scrolling. Preheat rejects malformed temperatures. For 35 recognised codes without a native message, Control shows ELEGOO’s explanation and the matching help page.
- **Responsiveness and recovery.** Compatible browsers receive compressed pages and translations. Network settings persist across restarts. Control checks the network manager before offering a narrowly scoped DHCP repair. Panel updates check the target and show progress. Compatible rollback paths preserve the current RFID journal. CC2 Assist handles native meshes and calibration backups separately from Control preferences.

<details>
<summary><strong>20 CC2 Control contributions and credits</strong></summary>

| Pull requests | Contributor | What changed |
| --- | --- | --- |
| [#427](https://github.com/Neme77/centauri-carbon-2-community/pull/427), [#449](https://github.com/Neme77/centauri-carbon-2-community/pull/449) | [lpgamerzockt-ops](https://github.com/lpgamerzockt-ops) | Compressed page and language delivery, explicit responses for oversized files and size checks. |
| [#429](https://github.com/Neme77/centauri-carbon-2-community/pull/429), [#433](https://github.com/Neme77/centauri-carbon-2-community/pull/433), [#448](https://github.com/Neme77/centauri-carbon-2-community/pull/448) | [lpgamerzockt-ops](https://github.com/lpgamerzockt-ops) | Translated Spoolman sync feedback, immediate sync after connection changes, larger spool records, safer reply handling and retries under memory pressure. |
| [#432](https://github.com/Neme77/centauri-carbon-2-community/pull/432), [#438](https://github.com/Neme77/centauri-carbon-2-community/pull/438), [#442](https://github.com/Neme77/centauri-carbon-2-community/pull/442) | [lpgamerzockt-ops](https://github.com/lpgamerzockt-ops) | Documented 29 API routes, fixed timing issues in mesh previews and expanded CI checks for previews and chamber controls. |
| [#435](https://github.com/Neme77/centauri-carbon-2-community/pull/435) | [lpgamerzockt-ops](https://github.com/lpgamerzockt-ops) | Stricter manual preheat input and range checks for stored numbers. |
| [#437](https://github.com/Neme77/centauri-carbon-2-community/pull/437) | [Neme77](https://github.com/Neme77) | Optional ELEGOO-style layout with Community colours, suggested by **fffuffff** in [#428](https://github.com/Neme77/centauri-carbon-2-community/issues/428). |
| [#439](https://github.com/Neme77/centauri-carbon-2-community/pull/439), [#451](https://github.com/Neme77/centauri-carbon-2-community/pull/451) | [Neme77](https://github.com/Neme77) | Visible and searchable Spoolman IDs for **onezero1010101** ([#430](https://github.com/Neme77/centauri-carbon-2-community/issues/430)) and manual sync for **HeiderakCZ** ([#450](https://github.com/Neme77/centauri-carbon-2-community/issues/450)). |
| [#444](https://github.com/Neme77/centauri-carbon-2-community/pull/444) | [Neme77](https://github.com/Neme77) | Network manager recognition and DHCP repair restricted to verified mismatches. |
| [#445](https://github.com/Neme77/centauri-carbon-2-community/pull/445) | [efiten](https://github.com/efiten) | ELEGOO error messages and documentation links, with Hungarian review by **pezso92**. |
| [#453](https://github.com/Neme77/centauri-carbon-2-community/pull/453), [#455](https://github.com/Neme77/centauri-carbon-2-community/pull/455) | [Neme77](https://github.com/Neme77) | Ember and Rose themes, plate-menu behaviour and selected-spool contrast. |
| [#456](https://github.com/Neme77/centauri-carbon-2-community/pull/456) | [Neme77](https://github.com/Neme77) | Longer PID wait, panel and startup checks, separate RFID helper identification, retained state and rollback handling, and Assist backup improvements. Thanks to **Headshotxoxo** for [#461](https://github.com/Neme77/centauri-carbon-2-community/issues/461). |
| [#460](https://github.com/Neme77/centauri-carbon-2-community/pull/460) | [AJIADb9](https://github.com/AJIADb9) | Printer name and backup support, optional per-printer Spoolman slot field creation and updates, and clearer warning contrast. |
| [#462](https://github.com/Neme77/centauri-carbon-2-community/pull/462) | [Neme77](https://github.com/Neme77) | Remaining grams and low-spool indicators requested by **dallenk** in [#459](https://github.com/Neme77/centauri-carbon-2-community/issues/459). |
| [#469](https://github.com/Neme77/centauri-carbon-2-community/pull/469) | [Neme77](https://github.com/Neme77) | Object exclusion tied to the active job, with the report and initial reproductions by **jcswearingin0515-glitch** in [#468](https://github.com/Neme77/centauri-carbon-2-community/issues/468). |

</details>

<details>
<summary><strong>22 further pull requests, adapted contributions and credits</strong></summary>

| Pull request | Contributor | What changed |
| --- | --- | --- |
| [#465](https://github.com/Neme77/centauri-carbon-2-community/pull/465) | [Noahwhite2014](https://github.com/Noahwhite2014) | Long-press nozzle and build plate menus on classic Home, adapted in [#514](https://github.com/Neme77/centauri-carbon-2-community/pull/514) from the work that superseded [#315](https://github.com/Neme77/centauri-carbon-2-community/pull/315). |
| [#471](https://github.com/Neme77/centauri-carbon-2-community/pull/471) | [Neme77](https://github.com/Neme77) | Preserved contributor history and credit for the touchscreen work. |
| [#472](https://github.com/Neme77/centauri-carbon-2-community/pull/472) | [Neme77](https://github.com/Neme77) | Made the homepage downloads easier to find and clarified package selection. |
| [#475](https://github.com/Neme77/centauri-carbon-2-community/pull/475) | [AJIADb9](https://github.com/AJIADb9) | Preselect the single matching Canvas slot by material and colour. You still confirm the start. |
| [#478](https://github.com/Neme77/centauri-carbon-2-community/pull/478) | [andrewmcdan](https://github.com/andrewmcdan) | Andrew McDaniel added internal and USB storage browsing, folder search, breadcrumbs and uploads to the current folder. |
| [#481](https://github.com/Neme77/centauri-carbon-2-community/pull/481) | [AJIADb9](https://github.com/AJIADb9) | Added line-ending rules and CI checks to keep pinned sources consistent across operating systems. |
| [#486](https://github.com/Neme77/centauri-carbon-2-community/pull/486) | [Neme77](https://github.com/Neme77) | Completed fan-panel backgrounds on the classic screen after [pezso92](https://github.com/pezso92) reported [#484](https://github.com/Neme77/centauri-carbon-2-community/issues/484). |
| [#487](https://github.com/Neme77/centauri-carbon-2-community/pull/487) | [Neme77](https://github.com/Neme77) | Added European Portuguese with regional browser language detection. |
| [#493](https://github.com/Neme77/centauri-carbon-2-community/pull/493) | [Neme77](https://github.com/Neme77) | Added Simple Screw Tilt with four-corner measurements and thread choices. |
| [#494](https://github.com/Neme77/centauri-carbon-2-community/pull/494) | [Neme77](https://github.com/Neme77) | Adapted the browser portion of [PaperCompiler](https://github.com/PaperCompiler)’s [#454](https://github.com/Neme77/centauri-carbon-2-community/pull/454) for custom colours, dashboard widgets, layouts and portable profiles. |
| [#495](https://github.com/Neme77/centauri-carbon-2-community/pull/495) | [Neme77](https://github.com/Neme77) | Allow a plausible browser clock to correct an uninitialised printer clock while idle. |
| [#497](https://github.com/Neme77/centauri-carbon-2-community/pull/497) | [Neme77](https://github.com/Neme77) | Themed the classic Control page and fan detail windows. |
| [#498](https://github.com/Neme77/centauri-carbon-2-community/pull/498) | [Neme77](https://github.com/Neme77) | Added a scale drawing, screw numbers and turn arrows to Simple Screw Tilt. |
| [#499](https://github.com/Neme77/centauri-carbon-2-community/pull/499) | [Neme77](https://github.com/Neme77) | Restored the chamber icon and matched the fan window backgrounds. |
| [#501](https://github.com/Neme77/centauri-carbon-2-community/pull/501) | [Neme77](https://github.com/Neme77) | Corrected keypad text, chamber artwork and fan adjustment buttons. |
| [#502](https://github.com/Neme77/centauri-carbon-2-community/pull/502) | [Neme77](https://github.com/Neme77) | Show the firmware versions reported by the printer and explain update requirements. |
| [#504](https://github.com/Neme77/centauri-carbon-2-community/pull/504) | [Neme77](https://github.com/Neme77) | Restore compatible backup sections across firmware families and allow longer bed PID tuning. Saving remains explicit. |
| [#505](https://github.com/Neme77/centauri-carbon-2-community/pull/505) | [Neme77](https://github.com/Neme77) | Made offline assembly and verification reproducible with pinned public builder inputs. |
| [#508](https://github.com/Neme77/centauri-carbon-2-community/pull/508) | [Neme77](https://github.com/Neme77) | Distinguish translucent and transparent spools while keeping RGB matching. Thanks to [Sceletor](https://github.com/Sceletor) for [#503](https://github.com/Neme77/centauri-carbon-2-community/issues/503). |
| [#509](https://github.com/Neme77/centauri-carbon-2-community/pull/509) | [Neme77](https://github.com/Neme77) | Choose the standard order or Y → X → Z for manual Home All without changing print startup. |
| [#514](https://github.com/Neme77/centauri-carbon-2-community/pull/514) | [Neme77](https://github.com/Neme77) | Integrated the two-model Combo, Control 1.2.37 and the features described above. Includes the controls, sensor, Console and camera work from [AJIADb9](https://github.com/AJIADb9)’s [#524](https://github.com/Neme77/centauri-carbon-2-community/pull/524). |
| [#518](https://github.com/Neme77/centauri-carbon-2-community/pull/518) | [Neme77](https://github.com/Neme77) | Link spool consumption to a job UUID. Thanks to [DooshPastesh](https://github.com/DooshPastesh) for [#517](https://github.com/Neme77/centauri-carbon-2-community/issues/517) and the Spoolman report in [#516](https://github.com/Neme77/centauri-carbon-2-community/issues/516). |

</details>

## The CC2 Control experience

| Area | Available workflows |
| --- | --- |
| Dashboard and printing | Printer/job state, progress, temperatures, fans, live Z offset, camera, quick actions and emergency stop. |
| Files and slicers | Internal/USB G-code management, previews, upload, print setup, calibrated starts, print history and OrcaSlicer integration. |
| Queue | Prepare jobs and copies in advance. The normal continuation waits for the operator. Automatic continuation is an explicit choice for an appropriate self-clearing-bed workflow. |
| Job map | Objects, exclusion and a thinned extrusion path for the selected layer. Enable object labelling in OrcaSlicer to access the current expanded map. Path parsing itself does not require labels. |
| Plates and calibration | Build-plate library, Side A/B, stored meshes, temperature/nozzle-aware workflows, screw levelling/tramming, PID, Pressure Advance, Input Shaper and advanced calibration tools. |
| Filament | Canvas slots, external spool/TPU, local spool inventory, Spoolman connection, material profiles and reviewed RFID assignment where supported. |
| Thermal and fans | Nozzle/bed targets, chamber heating and filament drying, native fans, optional EXHAUST minimum and flap controls. Accessory integrations depend on the connected hardware. |
| Connections | Wi-Fi profiles, DHCP/static configuration and qualified USB Ethernet with confirmation/recovery. Unsupported adapters are not silently enabled. |
| Settings and upkeep | Custom themes and 12 languages, LAN-code configuration, selective app backups, updates with progress/logs, integrations and diagnostics. |

Features and controls depend on the hardware and current printer state. The
presence of an integration does not mean every accessory or combination has
been physically qualified. See the [changelog](CHANGELOG.md),
[testing guide](docs/TESTING.md) and [API documentation](cc2-control/docs/API.md).

## CC2 Control in pictures

<details>
<summary><strong>Classic touchscreen with the Community theme</strong></summary>

<a href="docs/images/native-display.png"><img src="docs/images/native-display.png" alt="Classic CC2 Home screen with the Community theme" width="532"></a>

The CC2L keeps its own ELEGOO interface. The browser themes below are independent of both touchscreens.

</details>

Real printer screenshots by **Neme77** using the Swamp theme. Click a picture for the full view. The available controls and labels depend on the printer and accessories.

<p><strong>Dashboard · live camera, quick actions and printer status</strong></p>
<a href="docs/images/control-dashboard.png"><img src="docs/images/control-dashboard.png" alt="CC2 Control Dashboard in the Swamp theme, with live camera and printer status" width="960"></a>

<table>
<tr>
<td width="50%" valign="top">
<p><strong>Movement, temperatures, cooling and live Z offset</strong></p>
<a href="docs/images/control-control.png"><img src="docs/images/control-control.png" alt="CC2 Control: Movement, temperatures, cooling and live Z offset" width="460"></a>
</td>
<td width="50%" valign="top">
<p><strong>Canvas slots, colours and external spool controls</strong></p>
<a href="docs/images/control-canvas.png"><img src="docs/images/control-canvas.png" alt="CC2 Control: Canvas slots, colours and external spool controls" width="460"></a>
</td>
</tr>
<tr>
<td width="50%" valign="top">
<p><strong>Interactive 3D bed mesh and saved profiles</strong></p>
<a href="docs/images/control-bed-mesh.png"><img src="docs/images/control-bed-mesh.png" alt="CC2 Control: Interactive 3D bed mesh and saved profiles" width="460"></a>
</td>
<td width="50%" valign="top">
<p><strong>G-code files, previews and local upload</strong></p>
<a href="docs/images/control-files.png"><img src="docs/images/control-files.png" alt="CC2 Control: G-code files, previews and local upload" width="460"></a>
</td>
</tr>
</table>

<details>
<summary><strong>Explore more: jobs, queue, history, connections and appearance</strong></summary>

<table>
<tr>
<td width="50%" valign="top">
<p><strong>Current job, camera and object exclusion</strong></p>
<a href="docs/images/control-job.png"><img src="docs/images/control-job.png" alt="CC2 Control: Current job, camera and object exclusion" width="460"></a>
</td>
<td width="50%" valign="top">
<p><strong>Print queue and prepared copies</strong></p>
<a href="docs/images/control-queue.png"><img src="docs/images/control-queue.png" alt="CC2 Control: Print queue and prepared copies" width="460"></a>
</td>
</tr>
<tr>
<td width="50%" valign="top">
<p><strong>Recorded jobs and print history</strong></p>
<a href="docs/images/control-history.png"><img src="docs/images/control-history.png" alt="CC2 Control: Recorded jobs and print history" width="460"></a>
</td>
<td width="50%" valign="top">
<p><strong>Wi-Fi settings and optional USB Ethernet support</strong></p>
<a href="docs/images/control-connections.png"><img src="docs/images/control-connections.png" alt="CC2 Control: Wi-Fi settings and optional USB Ethernet support" width="460"></a>
</td>
</tr>
<tr>
<td width="50%" valign="top">
<p><strong>Optional integrations and Canvas firmware status</strong></p>
<a href="docs/images/control-integrations.png"><img src="docs/images/control-integrations.png" alt="CC2 Control: Optional integrations and Canvas firmware status" width="460"></a>
</td>
<td width="50%" valign="top">
<p><strong>Appearance settings and Swamp theme selection</strong></p>
<a href="docs/images/control-appearance.png"><img src="docs/images/control-appearance.png" alt="CC2 Control: Appearance settings and Swamp theme selection" width="460"></a>
</td>
</tr>
</table>

</details>

## Built with the community

**Thank you to everyone who tested Community 4.5 on their own printers.** **Jiří** helped us follow an upgrade through to the first successful boot. **Barry** reported connection drops during long prints and checked the network update and subsequent restarts. Their reports helped us investigate separate issues on the classic CC2.

On the CC2L, **wannabe1st** and **csomortamas1980-eng** shared results across several builds in [#522](https://github.com/Neme77/centauri-carbon-2-community/issues/522). They checked the new ST7102 screen, printing, network access, MQTT and Canvas. Thank you to **wannabe1st** for [checking live video, RFID and the Home Assistant event sequence](https://github.com/Neme77/centauri-carbon-2-community/issues/522#issuecomment-7968264113), and to **csomortamas1980-eng** for [checking bed levelling and chamber preheating](https://github.com/Neme77/centauri-carbon-2-community/issues/522#issuecomment-7979980060) and [flagging the 30 and 50 mm Z steps](https://github.com/Neme77/centauri-carbon-2-community/issues/522#issuecomment-7981226042).

Thanks to **DamiBFryta** for the restart suggestion, **k69sknk** for the local events proposal ([#529](https://github.com/Neme77/centauri-carbon-2-community/issues/529)), **Miguelgamito1** for the purge controls report ([#526](https://github.com/Neme77/centauri-carbon-2-community/issues/526)) and **matefon** for the filament logs ([#528](https://github.com/Neme77/centauri-carbon-2-community/issues/528)).

Thanks also to **Foddix** for the recovery report ([#491](https://github.com/Neme77/centauri-carbon-2-community/issues/491)), **lpgamerzockt-ops** for the firmware analysis ([#490](https://github.com/Neme77/centauri-carbon-2-community/pull/490)) and **jcswearingin0515-glitch** for the object-exclusion reproductions ([#468](https://github.com/Neme77/centauri-carbon-2-community/issues/468), [#469](https://github.com/Neme77/centauri-carbon-2-community/pull/469)). The classic Home work builds on contributions from **Noahwhite2014**. **Neme77** maintained and integrated this RC with the community. The [changelog](CHANGELOG.md) records implementation and testing credits.

Thanks to **Surfoo**, **beanbo**, **Noahwhite2014**, **lpgamerzockt-ops**,
**pezso92**, **Skcycos**, **tharje**, the translators, reviewers and everyone who contributed
ideas, logs and printer time. Special thanks to the people who reproduced the
upgrade failures and helped verify the recovery paths.
Original authorship and the wider project history remain in the
[full credits](docs/CONTRIBUTORS.md) and [changelog](CHANGELOG.md).

Special thanks to the **#327** testers and investigators: **Eldurinn**,
**kalross**, **jgj1107**, **matefon**, **SVLoneStar**, **fechy**,
**RoisinDubh79**, **lpgamerzockt-ops** and **Noahwhite2014**. Their installation reports and recovery confirmations helped improve upgrades. [Individual contributions and report scope](docs/UPGRADE_CREDITS.md).

[Ryzehosting](https://ryzehosting.com/) — Thank you very much for supporting our project.

<a href="https://ryzehosting.com/"><img src="https://ryzehosting.com/assets/Ryzehosting_new_Logo_-_upscaled-removebg-preview%20BLACK-ChwCxitK.png" alt="Ryzehosting logo" width="200"></a>

## Buy me a coffee

If you enjoy my work and would like to buy me a coffee, your optional support
helps me keep developing, testing and exploring support for additional printer
models. The project remains open. A contribution is not required to use it and
does not promise support for an untested printer.

[Support the project with PayPal](https://www.paypal.com/cgi-bin/webscr?cmd=_donations&business=gino.nencioni%40gmail.com&item_name=CC2%20Community%20Firmware&currency_code=EUR)

## Sources and notices

[Source/build information](docs/SOURCE.md) · [License](LICENSE) ·
[Third-party notices](NOTICE.md) · [Release process](RELEASING.md)

Community code and vendor firmware have distinct licensing scopes. Obtain
required vendor/build inputs separately. Private signing material and printer
credentials are not included in the source repository.
