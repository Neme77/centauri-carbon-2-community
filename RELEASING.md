# Releasing

Checklist for publishing a release. A release is a Git tag plus the files attached to it. Published files are never replaced: a fix gets a new tag.

Firmware or native-component changes with uncertain compatibility require a
new complete firmware base and documented migration requirements. Compatible
panel feature updates continue through the normal application-update channel
with explicit base checks. Do not promise universal compatibility from a panel
version number alone. PR authors must provide the documentation and testing
evidence required by CONTRIBUTING.md before a change is selected for release.

## Where the version lives

`cc2-control/VERSION` is the only place the CC2 Control version is written, and `cc2-control/FIRMWARE_VERSION` the application updater compatibility-family identifier (currently `4.5`), not the full firmware patch-release label. The Makefile passes both to the compiler, `installer/package.py` and `builder/current/prepare.py` read it, and `tests/test_version_static.py` fails if a copy appears in code. The release tag (`V4.2-R5`), the README download links and the changelog name a release and are edited by hand.

## Checking files before upload

Keep the firmware and the Windows maintenance tool in separate staging directories.
Put each named file next to its `.sha256.txt` sidecar. From the repository root run

```sh
python3 tools/release/check_downloads.py /path/to/firmware /path/to/assist
```

This checks only the file names, byte counts and hashes listed in the
[installation guide](docs/INSTALL_COMBO.md#sha-256). It also checks the
embedded Windows executable against its checksum and ties the optional
display kit to the exact Combo. It never executes a package or contacts a
printer. A match does not establish hardware support, cryptographic signature
validity or readiness to publish. Verify the source snapshot, builder, signing
receipts and model-specific checks separately. Record the Assist ZIP and EXE checksums,
verify the scope of each model and document any blocked operations before
publishing Assist. Retain the current public links
until the corresponding GitHub assets and their checksums can be verified.

## Before tagging

1. Change `cc2-control/VERSION` if CC2 Control changes version. Change `cc2-control/FIRMWARE_VERSION` only when the application updater compatibility family changes; it is not the full firmware patch-release label.
2. Update `CHANGELOG.md` ([Keep a Changelog](https://keepachangelog.com/en/1.1.0/) format): rename `## [Unreleased]` to `## [<release name>] - YYYY-MM-DD`, check that every user-visible change since the previous release has an entry, add a new empty `## [Unreleased]` above it, and update the link references at the bottom (`[Unreleased]` compares the new tag with `HEAD`, and the new release links to its GitHub release).
3. Refresh the builder snapshot, which must contain exactly the committed `cc2-control/` tree (`test_cc2_control_source_snapshot.py` fails otherwise). Commit everything else first, then on a clean tree run:
   ```sh
   python3 experimental/pr128-integration/sync_source.py
   ```
   It rewrites `builder/current/components/cc2-control/source/source.zip` and the pins in `builder/current/prepare.py` and `core/firmware_builder.py` (`SOURCE_COMMIT`, `SOURCE_SHA256`, `CC2_CONTROL_SOURCE_COMMIT`, `CC2_CONTROL_SOURCE_SHA256`), and the `BUILDER_SHA256` of `core/firmware_builder.py` in `builder/current/launch_helpers/run_build.py`. It pins `HEAD`, so commit the result as the last commit of the release branch and do not add commits that touch `cc2-control/` afterwards. Rebuild `cc2-control/web/` first if `web-src/` changed (see `AGENTS.md`).
4. Check the result: `python3 -m unittest discover -s builder/current/tests -p 'test_*.py'`.
5. CI is green on the release commit: host tests, sanitizers, ARM build, builder tests.
6. Fill in the real-printer checklist in [`docs/TESTING.md`](docs/TESTING.md) for this exact build: firmware hash, source commit, printer base version, date, tester, pass or fail per item. Keep it with the release notes.

## Panel catalog for the two Carbon models

Run `node cc2-control/installer/sign-catalog.mjs INDEX.json --check` before signing. Run `node cc2-control/tests/test_catalog_45se.mjs` to check the mixed catalog with a disposable key. The live catalog stays under `cc2-control/update-channel.cc2catalog` on `develop`.

| Installed base | Model | Channel | Earliest source | Required asset name |
| --- | --- | --- | --- | --- |
| Stable Edition | CC2 | `stable-45se-cc2` | 1.2.45 | `CC2_Control_<version>_45SE_Panel_Update.cc2update` |
| Stable Edition | CC2L | `stable-45se-cc2l` | 1.2.45 | `CC2L_Control_<version>_45SE_Panel_Update.cc2update` |
| R4.26 | CC2 | `stable-r426-cc2` | 1.2.40 | `CC2_Control_<version>_R426_Panel_Update.cc2update` |
| R4.26 | CC2L | `stable-r426-cc2l` | 1.2.40 | `CC2L_Control_<version>_R426_Panel_Update.cc2update` |

For each qualified source, set `firmware` to `4.5`, `from` to the exact installed version and `version` to a higher version. Give each row its own release URL. The two existing 4.4 Universal rows may continue sharing their original asset when only their channels differ. Keep the index within eight entries and 8192 UTF-8 bytes before signing.

Verify the downloaded release assets, byte counts, package signatures, model rejection and source fingerprints before signing the catalog. Check the signed catalog on both target verifiers before updating the live file. The browser checks for notifications automatically. Download and installation each require operator confirmation.

## Tagging and publishing

1. Merge the checked release branch into `develop`, then merge `develop` into `main`. Create the release tag on the resulting `main` commit, never on a `develop`-only commit. Verify that the checked application tree and source snapshot are unchanged before tagging.
2. Attach the firmware, the builder, the updater and the source archive, each with a `.sha256.txt` file.
3. Write the release notes: what changed, the checksums, the printer base version and what was tested on hardware.
4. Update the README download links and checksums.

## After publishing

Never replace or delete an attached file. If something is wrong, publish a new tag (for example `V4.2-R6`) and say in its notes what it replaces.

For application-only releases, retain the published complete-firmware and builder downloads. Publish the signed app, computer installer, corresponding sources, instructions and checksums. Optional experimental components are separate assets with their own compatibility and removal requirements. Keep the homepage concise; full history belongs in CHANGELOG.md and release notes. Preserve contributor and tester credits.
