# Analysis of ELEGOO firmware 2.2.0.3

### Summary

ELEGOO firmware 2.2.0.3 (OTA `02.02.00.03`) raises the version whitelist of the printer daemon from `[02.01.01.00, 99.99.99.99]` to `[02.02.00.00, 99.99.99.99]`. Keys and signatures are unchanged, so signing is not the blocker; the version range check is. A printer on 2.2.0.3 will very likely reject every package whose package-list version is below `02.02.00.00`, including the current community package (`02.01.01.13`) and the downgrade package (`02.01.01.07`).

The proposed way back: ship the same community package, but with a version `>= 02.02.00.00` in `ota-package-list.json`, signed with the existing signing process. There is exactly one marked spot for that in this PR (section "PLACEHOLDER").

This PR contains the complete analysis so you can rebuild the package yourself. It contains no step-by-step instructions and no other code changes.

### Evidence levels used below

| Level | Meaning |
|---|---|
| **read** | read in the extracted files or in the disassembly of the daemon (llvm-objdump, ARM) |
| **measured** | actually executed on a Mac, result seen (for example signature verification) |
| **not verified on device** | assumption; can only be confirmed on a real printer |

Nothing was executed on a printer. No script from the firmware was ever run.

### 1. Structure of the update file (read + measured)

The file is about 102.8 MB (sha256 starts with the hex digits `0487 a108`, written with a space).

| Layer | Content |
|---|---|
| Outer: ELEG header (512 bytes) + zip | Header: magic "ELEG", type 0x04 (zip package), embedded name `cc2_eeb001_02.02.00.03_<timestamp>.zip`, SHA-256 checksum and RSA-2048 signature. Payload is not encrypted. |
| Inside the zip | `ota-package-list.json.sig` and `cc2_eeb001_02.02.00.03_<timestamp>.swu.sig`, both with an ELEG header, payload AES-256-CBC encrypted |
| Package list | `{"packages":[{"file":"cc2_eeb001_02.02.00.03_<timestamp>.swu.sig","hash":"<sha256 of the swu.sig>"}],"version":"02.02.00.03","update_class":"00.00.00.00"}` |
| swu (cpio) | `sw-description`, `resource`, `kernel`, `rootfs` (squashfs, xz), `uboot`, `boot0` |

Tool used (read/decrypt only): `cc2_sig_tool_v1.1.py` from this repo.

The device installs A/B: when system A runs, B is written (bootB, rootfsB, resourceB) and `boot_partition` is switched; the other way round likewise (read in `sw-description`).

### 2. Comparison 02.01.01.13 -> 02.02.00.03

**Unchanged** (read, files byte-identical):
- Keys: `aes_key.key`, `public_key.pem`, `otakey.pem`, `swupdate_public.pem`
- Installer: `swupdate_cmd.sh`, `S99swupdate_autorun`, `sw-description`
- Printer daemon `daemon-000` (contains the update check), `uboot`, `boot0`, `resource`
- OS version 01.02.12.01, GUI version 01.01.11.03

**Changed** (read):
- `update_whitelist.conf`: `[02.01.01.00,99.99.99.99]` -> `[02.02.00.00,99.99.99.99]` (this is the downgrade/community block)
- `versions.json`: `ota_version` 02.01.01.13 -> 02.02.00.03; `elegoo_version` 10.20.21.16 -> 12.08.15.42
- New kernel; new `gui` and `elegoo_printer` binaries; camera firmware v1.2.10 -> v1.2.11
- New: `cacert.pem`, `libpaho-mqtt3a` (MQTT). Removed: `ffmpeg`, `ffprobe`
- Neither ELEGOO image contains SSH (no dropbear/sshd). SSH only came with the community firmware. (read)

### 3. Signature finding (measured)

All four packages on the test stick verify with ELEGOO's `public_key.pem` and fail with `otakey.pem`:
ELEGOO .13, community 4.4.4, downgrade 4.4.3 and ELEGOO 2.2.0.3.

So the community package is validly signed with the vendor key, and 2.2.0.3 uses the same keys as .13. The signature is not what blocks the community package.

### 4. Where the block sits (read, in the machine code of `daemon-000`)

- `Actuator::_update_package` (0x3f7a8) reads the version from the package list (`_get_package_list_ota_version`) and, at 0x3fd10, calls `_update_check_version_range` (0x40f78) **unconditionally**. That function reads `update_whitelist.conf` and compares using `version_to_uint`.
- Both update paths end there: USB/local (`udisk_scan` -> `request_local_update` 0x43c10) and internet (`request_ota_update` 0x43920); caller is `Actuator::process()` 0x425fc.
- The daemon binary is identical in .13 and 2.2.0.3. Only the list changed.

A second possible lock (read): `swupdate_cmd.sh` passes `-N $swu_version` to swupdate if the boot variable `swu_version` is set. Whether it is set is not visible in the file (not verified on device).

### 5. Will a 2.2.0.3 printer accept the existing packages?

| Package | Version in package list | Signature | 2.2.0.3 whitelist | Expectation |
|---|---|---|---|---|
| Community 4.4.4 | 02.01.01.13 | valid (measured) | below range (read) | rejected (not verified on device) |
| ELEGOO .13 | 02.01.01.13 | valid (measured) | below range (read) | rejected (not verified on device) |
| Downgrade 4.4.3 | 02.01.01.07 | valid (measured) | below range (read) | rejected (not verified on device) |
| Community package repacked with version >= 02.02.00.00 | e.g. 02.02.00.04 | your signing process | inside range (read) | accepted (not verified on device) |

### 6. Proposed way (read, not verified on device)

Build the community stick package as before, but set the `version` in `ota-package-list.json` to at least `02.02.00.00` (sensible: higher than `02.02.00.03`, so it also counts as "newer"), and sign again. The content (community rootfs with SSH) can stay the same. The community firmware then ships its own open whitelist, and up- and downgrade work as before.

### PLACEHOLDER: the one spot to change

**This is the only place in this PR that needs your input.** No other code is changed.

File: `ota-package-list.json` (inside your package build)

Before (current community package):

```json
{
  "packages": [ { "file": "<unchanged>", "hash": "<unchanged>" } ],
  "version": "02.01.01.13",
  "update_class": "00.00.00.00"
}
```

After (placeholder, replace the marked value):

```json
{
  "packages": [ { "file": "<unchanged>", "hash": "<unchanged>" } ],
  "version": "<<< SET >= 02.02.00.04 HERE >>>",
  "update_class": "00.00.00.00"
}
```

One-line diff:

```
-  "version": "02.01.01.13",
+  "version": "<<< SET >= 02.02.00.04 HERE >>>",
```

Lower bound from the 2.2.0.3 whitelist is `02.02.00.00`; `02.02.00.04` or higher is suggested so it ranks above `02.02.00.03`. The package must be signed again afterwards.

### 7. Open points: only a real printer can answer these (all not verified on device)

1. Is the boundary inclusive (is `02.02.00.00` itself allowed)? The code reads that way; never seen on a device.
2. Does the second GUI path (files `ccpro_eeb001_...` -> `swupdate_cmd.sh -i` directly) bypass the whitelist? The strings exist in both GUI versions.
3. Does swupdate itself require a signed `sw-description`?
4. Is the boot variable `swu_version` set (the `-N` lock)?
5. Does the old community partition (the other A/B half) still boot? Switching would need root or UART.
6. What exactly does the display show when an update is rejected?

### 8. Limits of this analysis

- Everything was done on a Mac with the files. No printer was touched.
- Firmware scripts were read, never executed.
- All "rejected" / "accepted" expectations are derived from reading the code and are **not verified on device**.
