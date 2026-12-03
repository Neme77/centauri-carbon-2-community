# Centauri Carbon 2 Community Firmware

> **CC2 Control 1.2.31 is available.** Signed cumulative update, matching optional display kit and updated CC2 Assist. [Release notes and all downloads](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/CC2-Control-1.2.31-V4.4.4-Universal).

A community firmware and local control experience for the **ELEGOO Centauri
Carbon 2**, maintained by **Neme77** and built with the community.

[Discord](https://discord.gg/FGfCaFpm38) · [Facebook](https://www.facebook.com/groups/1658610779139107) · [Support](https://github.com/Neme77/centauri-carbon-2-community/issues) · [Contributors](docs/CONTRIBUTORS.md)

## Downloads

Choose the package for your task. All five downloads are listed below; the full firmware and the panel update are separate packages.

<table>
<tr>
<td width="50%" valign="top">

### CC2 Control 1.2.31

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Control-1.2.31-Universal.cc2update"><img src="docs/images/downloads/control-1.2.31.svg" alt="Download CC2 Control 1.2.31" width="340"></a>

Signed cumulative update for recognised Community 4.4.4, Universal 07 and 07 HU installations. Install through Settings → Updates or the bell.

[Instructions](https://github.com/Neme77/centauri-carbon-2-community/blob/main/docs/MANAGED_UPDATES.md) · [Checksums / release](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Control-1.2.31-Universal.cc2update.sha256.txt)

</td>
<td width="50%" valign="top">

### Original display style

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Original-Display-Style-1.2.31.zip"><img src="docs/images/downloads/display-style-1.2.31.svg" alt="Download Original display style" width="340"></a>

Optional original ELEGOO layout with Community colours, extra languages and preview/Back fixes. Requires CC2 Control 1.2.31 first. Manual SSH installation.

[Instructions](https://github.com/Neme77/centauri-carbon-2-community/blob/main/docs/ORIGINAL_DISPLAY_STYLE.md) · [Checksums / release](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Original-Display-Style-1.2.31.zip.sha256.txt)

</td>
</tr>
<tr>
<td width="50%" valign="top">

### CC2 Assist for Windows

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Assist-1.2.31-Windows.zip"><img src="docs/images/downloads/assist-1.2.31.svg" alt="Download CC2 Assist for Windows" width="340"></a>

Reviewed cleanup, native mesh/calibration backup and restore, and separate CC2 configuration backups. Existing FEL recovery functions remain beta.

[Instructions](https://github.com/Neme77/centauri-carbon-2-community/blob/main/docs/CC2_ASSIST.md) · [Checksums / release](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Assist-1.2.31-Windows.zip.sha256.txt)

</td>
<td width="50%" valign="top">

### Complete Community firmware

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.4.4/CC2_4.4.4_UNIVERSAL_07_HU_02.01.01.13.zip.sig"><img src="docs/images/downloads/community-universal07.svg" alt="Download Complete Community firmware" width="340"></a>

Universal 07 HU on ELEGOO 02.01.01.13. Full firmware for a first Community installation. Includes CC2 Control 1.2.29; apply the 1.2.31 update afterwards.

[Instructions](https://github.com/Neme77/centauri-carbon-2-community/blob/main/docs/FIRMWARE_UPGRADE.md) · [Checksums / release](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/V4.4.4)

</td>
</tr>
<tr>
<td colspan="2" valign="top">

### Original ELEGOO firmware

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.30-V4.4.4-Universal/cc2_eeb001_02.01.01.13_20261020214142.zip.sig"><img src="docs/images/downloads/original-elegoo-13.svg" alt="Download Original ELEGOO firmware" width="340"></a>

Unchanged official ELEGOO 02.01.01.13 archive, without CC2 Control or added SSH. Read the return-to-stock instructions before installing.

[Instructions](https://github.com/Neme77/centauri-carbon-2-community/blob/main/README.md#original-elegoo-firmware--optional-return-to-stock) · [Checksums / release](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.30-V4.4.4-Universal/cc2_eeb001_02.01.01.13_20261020214142.zip.sig.sha256.txt)

</td>
</tr>
</table>

The full Community and original ELEGOO archives are unchanged. The new clean-reset bases are still being validated and are not included in this release.

## CC2 Control 1.2.31 — what changed

- **Heated-bed PID:** the console wait increases from **15 to 30 minutes**, fixing a premature timeout while a long native calibration is still running. PID saving remains explicit; the timeout correction was tested with simulated durations on host and ARM.
- **Remaining filament in the print dialog (#459/#462):** each Canvas slot shows its assigned spool's **remaining grams and a bar** when tracking is enabled; low remaining filament is highlighted in amber.
- **Printer name (#460):** a custom name appears in the page header and browser tab, is included in backups and is used by Spoolman.
- **Spoolman:** visible IDs and ID search, manual synchronization, clearer translated sync results, larger records and the optional per-printer Canvas-slot field, with field creation and automatic assignment/removal.
- **Themes and controls:** Ember/Rose palettes, the **Ember selected-spool visibility fix (#455)**, plate-menu corrections, compressed pages/locales and stricter preheat input handling.
- **Object exclusion (#468/#469):** corrected cache identity and stale-state dispatch keep selections tied to the current print job. Credit: **jcswearingin0515-glitch** for the report and proposed correction.
- **Printer reports (#445):** reviewed ELEGOO messages and documentation links for recognised error codes without a native message, including Hungarian review.
- **RFID and native startup:** the active panel and managed helper are identified separately; synchronized startup corrects the native-process launch conflict. The update itself does not flash Canvas firmware.
- **Networking:** recognised .13 network manager, guarded DHCP repair, independent Wi-Fi address configuration and retained network settings across reboot.
- **Updates and rollback:** protected cumulative installation through the panel with progress, recognised retained states including **#461**, corrected slot-directory admission and rollback to **1.2.29/1.2.30** preserving the current RFID journal even if it changed after installation.
- **CC2 Assist:** improved reviewed cleanup recognition and backup/restore of native mesh and calibration files, independent of CC2 configuration backup.

Installation and rollback preserve current credentials, RFID state and calibrations. Historical credential differences are handled separately from the before/after checks of an operation. The release notes distinguish offline checks from physical validation.

[Complete release notes](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/CC2-Control-1.2.31-V4.4.4-Universal) · [Full changelog](CHANGELOG.md) · [Contributor credits](docs/CONTRIBUTORS.md) · [Report a problem](https://github.com/Neme77/centauri-carbon-2-community/issues)

The earlier 1.2.30 features remain included:

### Included from 1.2.30 — the managed update foundation

A substantial cumulative update: better print preparation, clearer filament
management, new themes, native touchscreen improvements and a managed update
path with a verified return to the previous installation.

This release brings together months of community work: original contributions,
reviews, translations, integration, compatibility investigations and patient
printer testing. The [changelog](CHANGELOG.md) records the individual changes;
the [credits](docs/CONTRIBUTORS.md) preserve their authors and testers.

The complete Universal 07 firmware remains based on **ELEGOO 02.01.01.13**
and installs CC2 Control 1.2.29. The signed 1.2.31 cumulative application update is a
separate package. An older 4.4.3 installation must first follow the documented
firmware migration; it is not a direct target of this application package.

### Highlights

- **Print preparation:** filament-bound queues, previews in Files and History,
  safer USB print import, a per-file layer map and improved live job views.
- **Bed levelling:** streamlined four-screw measurements, a fixed front-left
  reference with optimisation only by explicit choice, and comparison of saved
  meshes in 3D, heat-map and table views.
- **Canvas and Spoolman:** clearer slot-write feedback, corrected colour import,
  paged spool catalogues and visible handling of consumption awaiting delivery.
  Uncertain consumption is not automatically sent twice.
- **Camera and responsiveness:** a floating camera mini player, fewer unchanged
  console transfers and start-page cache revalidation.
- **Appearance:** twelve browser themes, including Aurora, Klipper, Dune, Swamp
  and KlipperScreen, with the Swamp selected-button readability fix. The browser
  interface supports eleven languages.
- **Original touchscreen:** fourteen selectable languages, including Hungarian,
  Czech and Polish, corrected large G-code previews, and a themed Back button
  that suppresses the touch passing through to the previous screen.

### Original touchscreen, Community theme

<a href="docs/images/native-display.png"><img src="docs/images/native-display.png" alt="Original Centauri Carbon 2 touchscreen with the Community Home theme" width="532"></a>

Existing project capture of the Community Home screen. Additional languages
are selected in the touchscreen's language menu; this image is not a capture
of that menu. The browser themes and the native touchscreen theme are separate.

### Prefer the original ELEGOO touchscreen layout?

Restore the original layout, icons and boot artwork while keeping the Community
colours, additional languages and preview/Back fixes.

**Install the exact matching CC2 Control 1.2.31 first. The display install/reboot/restore/reboot cycle has passed on the maintainer's printer.**
This kit does not work with 1.2.29 or other releases. It is a **separate,
manual/offline installation via SSH**, with Windows, macOS and Linux launchers;
it is **not delivered through the bell** and does not update CC2 Control.

Download the matching 1.2.31 kit from the card above and follow its included instructions.

Extract the whole ZIP. Run **Check** first, then **Install** after a passed
report, and reboot manually once after success. **Restore** returns to the
backed-up Community appearance. Keep the kit and backup; restore Community
appearance before a later firmware/panel update unless that release explicitly
supports this style. The 1.2.31 cumulative installer also recognises the published
1.2.30 style; keep the matching old kit and backup rather than using its Restore on 1.2.31.

## Open, extensible RFID — with validation still to do

Use the Canvas reader beyond the original producer filter:
**scan → review material, colour and temperatures → choose a slot → confirm**.
Material assignment and physical filament presence remain separate.

Activation is **optional and requested from Settings → Integrations**. Follow
the restart and validation prompts; the original Canvas firmware can be
restored. Once confirmed, the activation cannot be cancelled: CC2 Control
refuses printer changes until it is complete, and going back means restoring
the original Canvas firmware (a second transfer and two more full reboots). A Centauri Carbon 2 without Canvas needs no RFID activation, and
external-spool printing remains available.

The decoder and integration are open to new layouts and implementations.
Tested tag families do **not** establish universal compatibility with every
brand. Reports and documented tag-layout contributions will help expand that
coverage. Please include reproducible evidence; avoid publishing personal tag
data or credentials. Decoder-layout attribution remains with
**OpenRFID / DnG-Crafts**.

## The CC2 Control experience

| Area | Available workflows |
| --- | --- |
| Dashboard and printing | Printer/job state, progress, temperatures, fans, live Z offset, camera, quick actions and emergency stop. |
| Files and slicers | Internal/USB G-code management, previews, upload, print setup, calibrated starts, print history and OrcaSlicer integration. |
| Queue | Prepare jobs and copies in advance. The normal continuation waits for the operator; automatic continuation is an explicit choice for an appropriate self-clearing-bed workflow. |
| Job map | Objects, exclusion and a thinned extrusion path for the selected layer. Enable object labelling in OrcaSlicer to access the current expanded map; path parsing itself does not require labels. |
| Plates and calibration | Build-plate library, Side A/B, stored meshes, temperature/nozzle-aware workflows, screw levelling/tramming, PID, Pressure Advance, Input Shaper and advanced calibration tools. |
| Filament | Canvas slots, external spool/TPU, local spool inventory, Spoolman connection, material profiles and reviewed RFID assignment where supported. |
| Thermal and fans | Nozzle/bed targets, chamber heating and filament drying, native fans, optional EXHAUST minimum and flap controls. Accessory integrations depend on the connected hardware. |
| Connections | Wi-Fi profiles, DHCP/static configuration and qualified USB Ethernet with confirmation/recovery. Unsupported adapters are not silently enabled. |
| Settings and upkeep | Themes and eleven languages, LAN-code configuration, selective app backups, updates with progress/logs, integrations and diagnostics. |

Features and controls depend on the hardware and current printer state. The
presence of an integration does not mean every accessory or combination has
been physically qualified. See the [changelog](CHANGELOG.md),
[testing guide](docs/TESTING.md) and [API documentation](cc2-control/docs/API.md).

## CC2 Control in pictures

Real printer screenshots supplied by **Neme77**, captured on **CC2 Control
1.2.30 with the Swamp theme**. They illustrate the existing interface retained
by the cumulative update; the new 1.2.31 themes and Spoolman controls are
listed separately above. Click an image to open it at full resolution.
Available controls depend on printer state and connected accessories.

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

## Built, tested and recoverable

The integrated update was exercised offline in an ARM environment with the real
procd/ubus services on three recognised bases: published 4.4.4, Universal 07
and 07 HU. The sequence covered installation, full rollback, reinstallation
and a second rollback. Existing byte-identical test evidence was reused.

The DHCP-corrected candidate completed installation, confirmed Wi-Fi address
persistence across reboot, rollback and another healthy reboot on the maintainer's
printer. Current credentials, RFID and calibrations were preserved. A private
1.2.31 candidate also completed a real panel-initiated installation through the
protected cumulative dispatcher, displayed installer progress and remained
healthy after reboot. These results apply to that exact tested candidate.
The final signed 1.2.31 build completed panel installation and a healthy manual
reboot. Its matching display install/reboot/restore/reboot and native calibration
backup/restore/reboot also passed. Focused ARM cases cover rollback to 1.2.29 and
1.2.30 while retaining the current RFID journal. Existing identical proofs were reused.
The new clean-reset bases remain under development and are not part of this release.

The managed updater checks recognised components, stages the panel separately
and retains rollback evidence. Updates remain notified through the bell;
compatible future panel updates use the panel manager. Changes to the native
firmware still need their own compatibility qualification.

These checks make the update path more robust; they do not establish support
for every modified installation or eliminate power-loss and hardware risks.
The native Canvas auto-refill reports remain a separate investigation: no
auto-refill fix is claimed by the Spoolman changes.

## Original ELEGOO firmware — optional return to stock

[**Download original ELEGOO 02.01.01.13 (.zip.sig)**](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.30-V4.4.4-Universal/cc2_eeb001_02.01.01.13_20261020214142.zip.sig) · [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.30-V4.4.4-Universal/cc2_eeb001_02.01.01.13_20261020214142.zip.sig.sha256.txt)

This is the **unchanged vendor firmware archive**, provided for users who
specifically need to return to original ELEGOO firmware. It does **not** include
CC2 Control, Community features or the added SSH recovery access.

**You do not need this file to update CC2 Control to 1.2.31, install Community
Universal 07, or use CC2 Assist's bundled FEL recovery kit.** Use the download
matching your task in the table above. CC2 Assist already contains a separate,
modified original-base **.13 + SSH** recovery image; the vendor archive here
is not a replacement for that board-specific recovery procedure.

Before returning to stock, read [Installation — application updates and return
to stock](docs/INSTALL.md#application-updates-and-return-to-stock).
Restore modified Canvas firmware through its supported workflow first.
Reinstalling vendor firmware is different from a factory reset and does not
establish that persistent Community files have been removed. Ask for help if
you are unsure which recovery or installation route applies.

## CC2 Assist: illustrated FEL recovery guide

[**Download CC2 Assist for Windows — FEL beta**](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Assist-1.2.31-Windows.zip) · [ZIP checksum](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Assist-1.2.31-Windows.zip.sha256.txt) · [**Step-by-step illustrated guide**](docs/CC2_ASSIST.md)

Extract the whole ZIP and open **CC2-Assist.exe**. English and Italian are
available in the app. The ZIP includes XFEL, the .13 + SSH recovery images,
English instructions, the cable guide and report checklists.

<table>
<tr>
<td width="45%" valign="top"><strong>Real mainboard reference</strong><br>
<a href="docs/images/cc2-assist/cc2-mainboard-reference.jpg"><img src="docs/images/cc2-assist/cc2-mainboard-reference.jpg" alt="CC2 mainboard photograph showing the J6 header below SW2 and the buzzer to the right" width="330"></a></td>
<td width="55%" valign="top"><strong>Cable wiring and orientation</strong><br>
<a href="docs/images/cc2-assist/cc2-fel-cable-map.svg"><img src="docs/images/cc2-assist/cc2-fel-cable-map.svg" alt="J6 to USB-A wiring: GND to 4, D+ to 3, Dâˆ’ to 2, +5 V to 1" width="500"></a></td>
</tr>
</table>

1. **Prepare the cable:** follow the [photo, electrical mapping and continuity checks](docs/CC2_ASSIST.md#1-make-and-check-the-usb-fel-cable), with the cable unplugged at both ends.
2. **Read first:** disconnect printer mains, enter FEL using USB power only, identify the board and save a new read-only collection.
3. **Prepare and check:** generate the kit from that board's collection and wait for **GENERIC_FEL_READ_ONLY_PASSED**. A working printer can stop here.
4. **Recover only if needed:** factory recovery resets settings, G-code and calibrations. Wait for **FACTORY_RECOVERY_READY_FOR_MANUAL_BOOT_A** before disconnecting USB and booting manually on mains.
5. **Finish and report:** reconnect Wi-Fi, use **Finish recovery** to verify and save the protected identity/RFID backup, then retain the AFTER reports.

**Never combine PC USB power and printer mains in this procedure.**
Factory recovery is designed to preserve identity and RFID files and does not
flash the Canvas MCU. Its newer complete overlay/user-data reset remains
**beta and physically unverified on populated user data**. SSH cleanup is a
separate workflow that preserves calibrations. Read the [complete guide](docs/CC2_ASSIST.md)
before connecting or writing; keep private reports out of public issues.

## Recovery tools and support

**CC2 Assist** provides SSH diagnosis, verified backups and reviewed archive
cleanup. Cleanup has been exercised successfully on a real printer while
preserving RFID, calibrations and active components.

Its **FEL recovery remains beta**. Read-only collection was tried on both known
eMMC capacity variants; A-image writing, readback and boot to original-base
.13 + SSH were demonstrated on a spare board. The newer complete reset of
overlay and user data has offline validation but still needs a physical trial
with populated data. Factory reset clears settings, files and calibrations;
it is a different operation from SSH cleanup. Recovery images with SSH are
modified images, not byte-identical vendor firmware. See the release's included
English instructions, cable orientation guide and before/after report checklist.

**If something goes wrong, we will help investigate.** Open a
[support issue](https://github.com/Neme77/centauri-carbon-2-community/issues/new/choose)
with starting versions, exact package and the failed step. Keep logs and verified
backups. Send private captures privately, without posting passwords or LAN codes.
A refusal needs diagnosis; repeated flashing or deleting recovery records is
not a substitute. The clean firmware edition will follow separately.

## Built with the community

Thanks to **Surfoo**, **beanbo**, **Noahwhite2014**, **lpgamerzockt-ops**,
**pezso92**, **Skcycos**, the translators, reviewers and everyone who contributed
ideas, logs and printer time. Special thanks to the people who reproduced the
upgrade failures and helped verify the recovery paths. Firmware integration
and the extended physical qualification were carried out by **Neme77**.
Original authorship and the wider project history remain in the
[full credits](docs/CONTRIBUTORS.md) and [changelog](CHANGELOG.md).

Special thanks to the **#327** testers and investigators: **Eldurinn**,
**kalross**, **jgj1107**, **matefon**, **SVLoneStar**, **fechy**,
**RoisinDubh79**, **lpgamerzockt-ops** and **Noahwhite2014**. Their different
installation states, trial reports and recovery confirmations made the upgrade
work more complete. [Individual contributions and report scope](docs/UPGRADE_CREDITS.md).

[Ryzehosting](https://ryzehosting.com/) — Thank you very much for supporting our project.

<a href="https://ryzehosting.com/"><img src="https://ryzehosting.com/assets/Ryzehosting_new_Logo_-_upscaled-removebg-preview%20BLACK-ChwCxitK.png" alt="Ryzehosting logo" width="200"></a>

## Buy me a coffee

If you enjoy my work and would like to buy me a coffee, your optional support
helps me keep developing, testing and exploring support for additional printer
models. The project remains open; a contribution is not required to use it and
does not promise support for an untested printer.

[Support the project with PayPal](https://www.paypal.com/cgi-bin/webscr?cmd=_donations&business=gino.nencioni%40gmail.com&item_name=CC2%20Community%20Firmware&currency_code=EUR)

## Sources and notices

[Source/build information](docs/SOURCE.md) · [License](LICENSE) ·
[Third-party notices](NOTICE.md) · [Release process](RELEASING.md)

Community code and vendor firmware have distinct licensing scopes. Obtain
required vendor/build inputs separately; private signing material and printer
credentials are not included in the source repository.
