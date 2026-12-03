# CC2 Control 1.2.31 — cumulative update, display style and CC2 Assist

For recognised Community 4.4.4, Universal 07 and 07 HU installations. Supported
older panels can update directly. The full Universal 07 HU firmware remains
unchanged and includes panel 1.2.29; update Control separately afterwards.

## Downloads and installation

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

- Spoolman IDs, ID search, manual synchronization, clearer translated sync
  results, larger records, printer names and an optional Canvas-slot field.
- Remaining filament on Canvas slot cards in the print dialog (#459/#462).
- Ember selected-spool visibility correction (#455), Ember/Rose palettes,
  compressed page/locale delivery and stricter preheat input handling.
- PID console timeout correction for long bed calibration; existing calibration
  data is retained. The rotation-distance issue remains separately investigated.
- Object exclusion cache identity and stale-state dispatch correction (#468/#469).
- Protected cumulative panel dispatcher, progress reporting, recognised .13
  network manager and DHCP handling, RFID helper/panel identity separation and
  synchronized native startup. This update does not itself flash Canvas firmware.
- Reversible handling of the recognised retained installation state from #461;
  slot-directory admission and rollback preserve the current RFID journal even
  when it has changed since installation.
- Assist cleanup recognition and native calibration backup/restore, restricted
  to native user files. CC2 backup remains separate. These are not whole-system
  or Canvas firmware backups.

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

## Italiano — istruzioni essenziali

Aggiorna il pannello dalla campanella o da Impostazioni → Aggiornamenti usando
il file .cc2update, a stampante fredda e inattiva. Conserva backup e rapporti;
riavvia manualmente soltanto dopo il completamento. Il kit display è facoltativo:
estrai tutto, esegui Check.cmd, poi Install.cmd dopo PASS e riavvia manualmente.
Restore.cmd ripristina il display Community. Il nuovo CC2 Assist aggiunge backup
e ripristino delle sole mesh/calibrazioni native, indipendenti dal backup CC2.
Le nuove basi clean originale/community non fanno parte di questa pubblicazione.
