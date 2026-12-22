# Panel software in a complete firmware installation

The signed complete firmware is authoritative for the panel software it carries.
A firmware installation publishes that complete software set, including when a
previous beta reports the same application version. The old panel's version,
signature scope and executable hashes are not admission conditions for replacing
it. They do not authenticate the new firmware or make the old software suitable
for the new native base.

## Software and data boundaries

| Location | Installation policy |
| --- | --- |
| `/opt/usr/cc2-managed-bell-v1` | Archive previous software; publish the bundled supervisor and launchers. |
| `/opt/usr/cc2-panel-releases` | Archive previous software; publish the bundled backend, web files, contract and active pointer. |
| `/opt/usr/cc2-base-api1` | Archive previous software; publish the bundled API helpers and binding metadata. |
| `/opt/usr/cc2-control` | Preserve settings, preferences, spools, queue, plates and other user records. |
| `/opt/usr/cfg`, Wi-Fi/SSH credentials, calibration and backup locations | Preserve; not panel software destinations. |
| `/opt/usr/cc2-rfid` | Preserve lifecycle data. Native-base/RFID compatibility is a separate firmware boundary, never a panel cleanup operation. |

Firmware-owned system resources come from the new read-only image, including
the display, SSH service and panel publication source. Old writable overlay
copies must not select an earlier panel payload.

## First boot and retained display files

The CC2L L5 variant keeps the ELEGOO touchscreen software and driver.
Its `S95printer` waits for the firmware handoff and starts the vendor
service. CC2 Control 1.2.34 is the web panel on both hardware variants.
The L image has no classic touchscreen hooks. The two signed slots use different
native bindings even though their Control executable and web assets match.

### Classic CC2 controls

The matched Community display adds **Restart printer** at the end of Settings.
Review and confirm the request while the printer is idle and cool. Confirmation
expires after 25 seconds. See [restart behaviour](../experimental/native-popups/SETTINGS.md).
The [chamber shortcut](../experimental/native-popups/CHAMBER.md) requires
display pop-ups and an explicit accessory association. Hold the chamber
temperature on Home to open it. Normal taps are unchanged.

The classic Community Home screen sends a completed-print notification to the
camera when time-lapse is enabled. Cancellation and camera updates retain
the vendor path. On both variants, Control checks the response and MP4
structure before offering a download. This cannot recover missing frames.

### Classic migration from a previously used system

A system may retain an older 4.5 installation receipt after a return to the
Hungarian firmware. A narrowly matched inactive host can archive and replace
its optional host files. The check requires the expected receipts, a known
backup, no pending installation or transfer, and a cold boot. It does not
request a Canvas flash. Preserve unexpected state for review.

### Classic CC2 display alignment

The boot entry `S95printer` uses `cc2-migrating-printer`. It waits for the
firmware handoff, checks the writable display files and then delegates to
the vendor service. The launcher recognizes four exact older Community
GUI and library pairs, including the pair distributed with 1.2.30.
The GUI and library must match each other and the expected source hashes.
The script verifies the target against ROM, saves the old pair and records
a pending replacement before changing the library and GUI. An interrupted
swap requires matching files and a matching receipt.

With the current Community pair, the launcher can also update residual
1.2.30 Home X, Home Y and background images. It checks each copy under
`/opt/inst/images/theme_default` and `/opt/usr/images/theme_default` separately.
The original images are saved on user storage before atomic replacement.
If a rename is interrupted, only known old images still need work.
On the pinned native service, differing user files at these three paths
are excluded from the boot image sync. Other themes and fonts retain
their existing vendor behaviour. A semi-original or custom pair is left
in place. The matching optional semi-original kit includes Settings restart,
chamber controls and the same completed-print notification as Community.
Use the kit matched to the installed Control binary on a classic CC2 only.

CC2 Control keeps the optional Home menus off by default. When
the display cannot be verified it shows a disabled switch and a reason.

## Optional RFID at startup

The automatic active migration targets the known Community 4.4.4 profile.
For a verified disabled phase 10 record, the exact old activation marker
can remain on disk without activating the guard. Other inconsistent evidence
selects isolation with the verified passive filter. Protection of the native
decoder still requires intact boot files and a working loader. No Canvas
firmware transfer is scheduled at startup.

Use Settings → Integrations → Canvas firmware if the panel requests review.
Reconcile RFID appears only for eligible states. It checks the local record
and can archive a verified leftover marker after explicit confirmation.
It cannot read back the Canvas flash. Preserve the journal and original .44
backup. An interrupted or unknown operation requires review before transfer.
A normal restored journal does not require the reconciliation button.

## Required publication sequence

1. Authenticate the new firmware and its bundled panel archive, and verify the
   expected manifest, paths and permissions before moving old software.
2. Keep the old panel from starting or respawning during publication. A real
   process-reference check remains necessary; occupied files are not treated as
   unused merely because their version is old.
3. Extract the complete new software set into a private staging directory and
   verify it. Archive the previous software groups by rename, then publish the
   new groups. Do not delete the archive or traverse user-data paths for cleanup.
4. Verify the published groups against the new build's exact manifest. Commit
   the source receipt only after every group is present with the expected bytes.
   A receipt for an earlier source is not success for the new firmware.
5. Launch the new panel and check its actual version, service response and
   native connection. A source receipt proves file publication, not that these
   runtime checks passed.

Normal boots use the committed current-source receipt. They do not repeat
installation or full-payload hashing. Interrupted publication retains its stage,
archive and reports; only the same bound source can complete that transaction.

## Recovery and release boundary

Panel publication must not be a condition for starting the native printer UI
or SSH. A failed panel publication is reported as a panel failure, not successful
installation, and must leave a reachable recovery path. Returning to an old
panel on a different native base is not a valid automatic rollback policy.

The inactive-slot write/readback and boot-selection behavior of the complete
firmware installer require separate qualification. Panel transaction tests do
not prove flash recovery or resistance to a power failure during a firmware
write. Release remains pending until the exact assembled package has passed
those checks and the owner trial.
# Exhaust initialization

The immutable S24 helper prepares only the integrated exhaust marker, after the
shared data mount is writable and before S95 starts the native process. The
cavity library checks this marker in its constructor. This path verifies the
exact 4.5 module and retains the private-directory, link and maintenance-lock
checks; it does not depend on the later panel publication receipt. The manual
preparation path still requires the existing ready receipt. Neither path sends
fan, flap or Canvas commands, replaces user data or restarts services.
