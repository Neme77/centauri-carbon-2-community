# Original ELEGOO layout with Community colours

> Preparation for the matching 1.2.31 kit. Not released; final physical validation is pending. The currently published 1.2.30 kit and instructions remain available from the main homepage download card.

Separate manual/offline kit. This is not a firmware update and is never delivered through the bell.
Requires the released CC2 Control 1.2.31 with the exact recognised .13 native display and panel files.
Install the cumulative Control update first. Do not use the old 1.2.30 style kit or its Restore on 1.2.31.

1. Extract the entire ZIP into a writable folder. Keep the printer cold and idle; heater targets zero.
2. Windows: run Check.cmd. macOS/Linux: run sh Check.sh (Python 3.9+ and OpenSSH required).
3. Enter the printer IPv4 and SSH root password. Check must finish with STOCK_STYLE_DISPLAY_READ_ONLY_PASSED.
4. Run Install.cmd or sh Install.sh. Keep the kit and verified backup.
5. Wait for RFID_FILES_UNCHANGED and STOCK_STYLE_DISPLAY_APPLIED, then reboot manually once.
6. Verify colours, extra languages, previews and Back-button behaviour.

To restore Community appearance on the same supported 1.2.31 release, run Restore.cmd or sh Restore.sh.
Wait for COMMUNITY_DISPLAY_STYLE_RESTORED, then reboot manually once. Status reads the saved operation state.
No automatic reboot, firmware transfer or RFID activation is requested. Calibration/credential paths are outside the write list.
Unknown or changed files are refused. Stop and retain the report if any step fails; do not bypass guards.
Future updates may restore Community appearance. Use a matching style kit for the new release afterwards.

Validation: the 862 image/GUI/library target identities and payload bytes are unchanged from the previously tested manual kit.
Only the supported panel fingerprint and dependent archive/launcher checksums changed for 1.2.31.
The earlier apply/reboot/restore/reboot result is retained as prior evidence; the new 1.2.31 physical style check is pending.
ELEGOO retains ownership of its original artwork/code; existing Community language, preview and Back-fix credits remain unchanged.
