# CC2 Control 1.2.31 — cumulative update, display style and CC2 Assist

For recognised Community 4.4.4, Universal 07 and 07 HU installations. Supported
older panels can update directly. The full Universal 07 HU firmware remains
unchanged and includes panel 1.2.29; update Control separately afterwards.

## Downloads

<table>
<tr>
<td width="50%" valign="top">

### CC2 Control 1.2.31

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Control-1.2.31-Universal.cc2update"><img src="images/downloads/control-1.2.31.svg" alt="Download CC2 Control 1.2.31" width="340"></a>

Signed cumulative update for recognised Community 4.4.4, Universal 07 and 07 HU installations. Install through Settings → Updates or the bell.

[Instructions](https://github.com/Neme77/centauri-carbon-2-community/blob/main/docs/MANAGED_UPDATES.md) · [Checksums / release](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Control-1.2.31-Universal.cc2update.sha256.txt)

</td>
<td width="50%" valign="top">

### Original display style

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Original-Display-Style-1.2.31.zip"><img src="images/downloads/display-style-1.2.31.svg" alt="Download Original display style" width="340"></a>

Optional original ELEGOO layout with Community colours, extra languages and preview/Back fixes. Requires CC2 Control 1.2.31 first. Manual SSH installation.

[Instructions](https://github.com/Neme77/centauri-carbon-2-community/blob/main/docs/ORIGINAL_DISPLAY_STYLE.md) · [Checksums / release](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Original-Display-Style-1.2.31.zip.sha256.txt)

</td>
</tr>
<tr>
<td width="50%" valign="top">

### CC2 Assist for Windows

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Assist-1.2.31-Windows.zip"><img src="images/downloads/assist-1.2.31.svg" alt="Download CC2 Assist for Windows" width="340"></a>

Reviewed cleanup, native mesh/calibration backup and restore, and separate CC2 configuration backups. Existing FEL recovery functions remain beta.

[Instructions](https://github.com/Neme77/centauri-carbon-2-community/blob/main/docs/CC2_ASSIST.md) · [Checksums / release](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Assist-1.2.31-Windows.zip.sha256.txt)

</td>
<td width="50%" valign="top">

### Complete Community firmware

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.4.4/CC2_4.4.4_UNIVERSAL_07_HU_02.01.01.13.zip.sig"><img src="images/downloads/community-universal07.svg" alt="Download Complete Community firmware" width="340"></a>

Universal 07 HU on ELEGOO 02.01.01.13. Full firmware for a first Community installation. Includes CC2 Control 1.2.29; apply the 1.2.31 update afterwards.

[Instructions](https://github.com/Neme77/centauri-carbon-2-community/blob/main/docs/FIRMWARE_UPGRADE.md) · [Checksums / release](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/V4.4.4)

</td>
</tr>
<tr>
<td colspan="2" valign="top">

### Original ELEGOO firmware

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.30-V4.4.4-Universal/cc2_eeb001_02.01.01.13_20261020214142.zip.sig"><img src="images/downloads/original-elegoo-13.svg" alt="Download Original ELEGOO firmware" width="340"></a>

Unchanged official ELEGOO 02.01.01.13 archive, without CC2 Control or added SSH. Read the return-to-stock instructions before installing.

[Instructions](https://github.com/Neme77/centauri-carbon-2-community/blob/main/README.md#original-elegoo-firmware--optional-return-to-stock) · [Checksums / release](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.30-V4.4.4-Universal/cc2_eeb001_02.01.01.13_20261020214142.zip.sig.sha256.txt)

</td>
</tr>
</table>

**Highlights:** bed PID wait **15 → 30 minutes**; **remaining grams and bar** on Canvas slot cards in the print dialog.

<details>
<summary>Source code, checksums and licence</summary>

- [Exact panel source](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Control-1.2.31-Sources.zip)
- [Cumulative update and RFID integration source](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Control-1.2.31-Integration-Sources.zip)
- [CC2 Assist source and frozen build inputs](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Assist-1.2.31-Sources.zip)
- [Release SHA-256 checksums](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/SHA256SUMS.txt) · [Licence](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/LICENSE.txt)

The two unchanged full-firmware archives are hosted in their original releases; their instructions and checksum links are included above.

</details>

## Installation

- **CC2-Control-1.2.31-Universal.cc2update**: signed cumulative update. Upload in
  Settings → Updates or use the update bell. Use a cold, idle printer with zero
  heater targets; pause live video and retain backups. Follow completion before
  a manual reboot. Unknown installation states stop for review.
- **CC2-Original-Display-Style-1.2.31.zip**: optional original touchscreen layout
  with Community colours, extra languages and preview/Back fixes. Install the
  matching Control update first. Extract all files, run Check, then Install only
  after PASS. Reboot manually. Restore returns to Community appearance; keep the
  same kit and backup. Windows physical install/reboot/restore/reboot verified;
  macOS/Linux launcher binding checked offline.
- **CC2-Assist-1.2.31-Windows.zip**: updated maintenance app, reviewed cleanup,
  native mesh/calibration backup and restore, and independent CC2 backups.
  Its legacy window title still says 0.7.0 private beta; the executable is the
  exact tested maintenance build. Existing FEL functions remain beta. Native
  calibration restore requires a manual idle-printer reboot to load values.

## Changes

- **Heated-bed PID calibration:** the CC2 Control console wait limit increases
  from **15 to 30 minutes**, fixing a premature timeout while a long native bed
  calibration is still running. Save PID remains an explicit operation. The
  timeout regression was validated on host and ARM with simulated durations.
- **Remaining filament in the print dialog (#459/#462):** with spool tracking
  enabled, each Canvas slot card shows its assigned spool's remaining grams
  and a bar; low remaining filament is highlighted in amber.
- **Printer name (#460):** a custom name in Appearance identifies the printer in
  the page header and browser tab, is retained in backups and is used by Spoolman.
- **Spoolman:** visible spool IDs and ID search, manual synchronization, clearer
  translated sync results, larger records, and an optional per-printer Canvas
  slot field with automatic slot assignment/removal and field creation support.
- **Themes and interface:** Ember/Rose palettes, visible selected spool cards in
  Ember (#455), plate-menu corrections, compressed page/locale delivery and
  stricter preheat input handling.
- **Printer error messages (#445):** reviewed ELEGOO text for recognised error
  codes when the printer does not supply a message, including Hungarian review.
- **Object exclusion (#468/#469):** correct cache identity and stale-state
  dispatch so selections remain bound to the current print job.
- **Updates, RFID and networking:** protected cumulative panel dispatcher and
  visible progress; distinct panel/helper process identities; synchronized native
  startup; recognised .13 network manager and DHCP handling. The update itself
  does not flash Canvas firmware.
- **Compatibility and rollback:** reversible handling of the recognised retained
  state from #461, corrected slot-directory admission, and rollback toward
  1.2.29/1.2.30 preserving the current RFID journal even if it changed after install.
- **CC2 Assist:** improved reviewed cleanup recognition and independent native
  mesh/calibration backup and restore, restricted to native user files. CC2
  configuration backup remains separate.

The rotation-distance report remains a separate investigation; this release
makes no new correction claim for it.

## Validation and limits

Existing identical ARM proofs were retained. New cases cover the changed update,
rollback-to-1.2.29/1.2.30, evolving RFID journal, retained-state and cleanup paths.
The final signed candidate was installed through the panel with progress, then
manually rebooted on the maintainer's printer; display, Wi-Fi, controls and Canvas
worked. Canvas stock restore and modified-firmware reactivation cycles were also
verified. The matching display install and restoration completed on hardware.
Native calibration backup/restore and the following manual reboot were verified
on the same printer; restoring changed data onto a fresh clean base is not a
physical result of this release.

The update preserves the current RFID journal, credentials and calibrations;
display and Assist operations do not transfer Canvas firmware. Keep all reports
and backups if a step stops. Do not remove locks/journals, bypass fingerprints or
repeat a failed write automatically. No automatic reboot is added.

The new stock/community clean-reset bases are **not included**: their physical
qualification is still pending. PR #465 is excluded from these shipped binaries.
Exact matching source archives accompany this release; the develop branch may
already contain later work. SHA256SUMS.txt identifies every release asset.

## Credits and source

Original authorship is retained. Thanks to lpgamerzockt-ops (#427, #432, #433,
#435, #438, #442, #448, #449), AJIADb9 (#460), efiten (#445), pezso92 for Hungarian
review, and all prior contributors. Remaining-filament feedback: dallenk (#459),
integration #462 by Neme77. Object-exclusion report and proposed correction:
**@jcswearingin0515-glitch**, issue #468, integrated through #469 by Neme77.
Thanks to Surfoo, beanbo, tharje, the translators and patient field testers.
Neme77 maintains integration, packaging and physical qualification. Existing
ELEGOO, OpenRFID/DnG-Crafts and other third-party acknowledgements remain in the
README and contributor history; vendor code/artwork retains its ownership.
