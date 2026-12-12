# Assemble the qualified complete firmware

`builder/current/assemble.py` assembles Community **4.5**, CC2 Control **1.2.32**,
and SSH on the exact vendor **02.02.00.03** base. It is an offline image builder;
it does not connect to a printer, install firmware or reboot anything.
The legacy builder and its qualified defaults are unchanged.

## Explicit external inputs

The repository supplies the assembly code, runtime templates and the complete
relative input inventory in `builder/current/profiles/stock2203.json`.
Supply a directory whose files match that inventory. Its 783 regular files are
grouped as follows; the profile lists every individual filename and SHA-256:

| Directory | Required content |
| --- | --- |
| `vendor/` | Decrypted official `swu.plain` and its original `rootfs` image. |
| `tools/` | The qualified Linux SquashFS 4.6.1 `mksquashfs` and `unsquashfs`. |
| `rootfs-delta/` | Qualified native modules, launchers and Connections source/runtime tree. |
| `native/` | Patched vendor executables, display module, application, updater and HTTPS helper. |
| `images/` | The qualified display resources at their image-relative paths. |
| `ssh/` | Qualified OpenSSH program, init script and configuration. |
| `panel/` | Managed supervisor, signed application slot, API/RFID helpers, admission readers and defaults. |

These are **prepared component inputs**, not source files to compile during
assembly. Component compilation/qualification is a separate step. The accepted
components can be reused without running their previous matrices. Missing,
changed, extra or linked input files are rejected. The signed slot must contain
the exact profiled application files and the 4.5 native bindings.

Vendor images, prepared binaries, AES material and private signing keys are not
committed to Git. Obtain restricted inputs through the existing authorized
project build/release process. A checkout alone does not provide those inputs;
there is no hidden download or fallback to another firmware family.

Keep the RSA private key and the 32-byte vendor AES key outside the input bundle.
The already qualified panel slot is reused with its existing Ed25519 signature;
no panel private key is needed to assemble this image. Both the original and
Community outer signing modes require an explicit matching RSA key.

## Persistent overlay clean

`/` on the printer is an overlay: the firmware image below, `/overlay/upper` (partition `rootfs_data`) above. That
partition survives every A/B update, so a file left there by an earlier kit or tool (a display executable, images,
init scripts, `fstab`) hides the file of the same name in the new image. The generated
`lib/preinit/79_zz_cc2_overlay_clean` runs before the overlay is mounted, once per image (its id covers every other
changed entry of the image). It moves everything in `upper` except the keep list to
`/overlay/cc2-archive/<id>/run-N/upper` on the same partition, with `moved.txt` and `kept.txt`. Kept: SSH host keys,
`passwd`/`shadow`/`group`, `etc/config/network`, `wireless`, `system`, `smartlinkd`, `wpa_supplicant*` and the
already-run `etc/uci-defaults`. `etc` and its kept folders are rebuilt as new directories, so an opaque directory from
before cannot hide the new image. It never stops the boot. To undo it, move the archived entries back into
`/overlay/upper` from a shell started before the overlay is used (for example the failsafe shell).

## Read-only composition check

Run with Python 3.11 or newer, on Windows or Linux:

```sh
python3 builder/current/assemble.py --inputs /srv/cc2-inputs --verify-inputs
```

This verifies the input closure, all pins, panel payload/binding closure, runtime
templates and the complete output recipe. It regenerates the 29 bootstrap files
in memory and compares their exact bytes and modes with the qualified candidate.
The recipe accounts for all 808 changed inventory entries, including directories
and boot links. It writes no files and needs no private key. This mode does not
claim to have built an image or verified a fresh package signature.

## Assemble and verify a new signed package

Use Linux as root (Ubuntu under WSL is supported), with Python 3.11+, OpenSSL
supporting Ed25519, `cpio`, and at least 1.8 GiB of free scratch space. The pinned
SquashFS programs come from the external inputs. Choose new work/output paths;
their parents must exist. Work, output, inputs and keys are separate locations.

```sh
sudo python3 builder/current/assemble.py \
  --inputs /srv/cc2-inputs \
  --work /var/tmp/cc2-assembly \
  --output /srv/cc2-output/CC2_4.5_1.2.32_SSH.zip.sig \
  --signing-mode community \
  --private-key /secure/community-rsa.pem \
  --aes-key /secure/vendor-aes.bin
```

Use `--signing-mode stock` with the matching original RSA key when preparing an
authorized original-trust bootstrap package. No signing key is selected from a
default private-key path. Public verification keys remain pinned in the builder.

The builder authenticates the retained signed panel, extracts the pinned vendor
RootFS, places only the enumerated components, sets the qualified directory/file
modes and boot links, and audits the result against the complete accepted delta.
It checks the console device, mount point, service entries, SSH dependencies and
retained Canvas payload before packaging. The original bootloader, kernel and
boot resources remain unchanged. No user-data reset or Canvas flash is added.

The existing packager then compresses and re-extracts the whole RootFS, comparing
every file byte, mode, link and device node. It rebuilds and re-extracts the SWU,
signs the inner firmware, manifest and outer envelope, and verifies all three
signatures and the decrypted package contents before publishing the new output.

`assembly-result.json` and `inventory-delta.json` remain in the work directory.
An existing work/output path is refused, and a failed build retains its scratch
instead of retrying automatically. Image assembly is separate from permission
to install or publish a release.

Reproducibility here means the same qualified filesystem contents, permissions,
links, native bindings and package semantics. Encrypted package bytes and their
SHA-256 can differ because each build uses fresh encryption IVs and container
timestamps. IVs are not fixed or reused to force identical encrypted artifacts.

## Validation scope

The previous native, display, startup, RFID, panel and signing qualifications are
reused. The new tests cover only input relocation/boundaries, output composition,
slot closure, CLI selection and the audited handoff to the packager. They do not
simulate printer installation, power-loss recovery or a Canvas flash.
