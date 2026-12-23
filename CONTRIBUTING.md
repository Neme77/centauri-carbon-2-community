# Contributing

Contributions, test reports and focused bug fixes are welcome.

## Before opening a change

1. Reproduce the issue against the current `develop` branch and state the exact firmware base and panel version.
2. Keep one logical change per pull request.
3. Add or update a regression test where practical.
4. Run the CC2 Control test suite and the relevant builder tests.
5. Document any behaviour, protocol or installation change.

## Author responsibilities and reference guidelines

PR authors must document and test their own changes before requesting a
merge. Follow this guide, [AGENTS.md](AGENTS.md), [Testing](docs/TESTING.md)
and [Releasing](RELEASING.md). CI supplements the author's evidence; it does
not replace it or transfer qualification work to the maintainer.

Every PR must state the problem and reproduction, the resulting behaviour,
compatibility scope, tests actually run and their results, and any untested
cases. Include the commands and a concise log/result reference. For hardware,
motion, heating, Canvas, camera, networking, storage or firmware changes,
identify the printer/base used and separate offline simulations from real
printer tests. If hardware testing is unavailable, mark the PR as draft or
explicitly request a tester; do not claim it is ready for release.

Maintain the existing guards, bounded memory/work, personal-data preservation
and recovery path. Explain changes to any of them. Add a regression test for
a reproducible defect where practical, and document why a required check was
not run. Record user-visible changes and original contributor credits in the
changelog. Documentation intended for release is in English.

Changes to firmware or native components with uncertain compatibility require
a new complete firmware base and a reviewed migration. Compatible panel-only
features continue through the normal application-update path. Declare the
supported base explicitly; do not distribute a native compatibility change as
a routine panel update merely because it fits the same archive format.

## Repository conventions

- Current files use stable paths. The CC2 Control version is written only in `cc2-control/VERSION`; release tags and the changelog name releases (see [`RELEASING.md`](RELEASING.md)), not working filenames.
- Generated firmware, binaries, credentials and private signing keys are never committed.
- Do not rewrite published history to tidy commit counts. Use a focused branch and squash it when merging if appropriate.
- Keep vendor material separate and record its origin and checksum.
- User-facing documentation is written in English; the UI may contain supported translations.

## Line endings

Most files in `cc2-control/`, `builder/current/` and `experimental/` are stored
byte for byte (`-text` in `.gitattributes`), and these trees hold both CRLF and
LF files. Git does not convert those files on checkout or commit, and
`core.autocrlf` has no effect on them. The exceptions are the paths that
`.gitattributes` marks `text eol=lf` after the `-text` lines
(`cc2-control/web-src/**/*.ts`, `cc2-control/web-src/**/*.tsx`,
`cc2-control/web-src/biome.json`, `experimental/**/*.awk` and
`experimental/**/*.sh.in`): Git stores and checks them out with LF.

- Existing files keep their current line endings. Do not convert a whole file
  from CRLF to LF or back in a pull request, even when the file is otherwise
  changed; a repository-wide conversion is a separate, planned change.
- New lines in a file use that file's existing ending.
- Shell scripts that run on the printer (`*.sh`, `*.sh.in`, `*.init`,
  `cc2-configure`) use LF.
- Hash-pinned inputs (listed at the top of `.gitattributes` and checked by
  `builder/current/tests/test_pinned_inputs.py`) stay byte-exact, including
  their encoding. Never update a pin to accept a formatting change.

`.editorconfig` sets `end_of_line` for every path whose files all share one
ending today and leaves the rest to the editor, which keeps the ending a file
already has. Use an editor with EditorConfig support, and turn off any
"normalize line endings on save" option.

CI fails a pull request that flips the line endings of an existing file. To
check before pushing, and to restore the original endings of flagged files in
the working tree:

```sh
python3 .github/scripts/check-line-endings.py upstream/develop   # or origin/develop
python3 .github/scripts/check-line-endings.py --fix upstream/develop
```

`git diff --ignore-space-at-eol` shows the real changes of a diff that touches
every line.

## Tests

For UI translations, edit `cc2-control/web-src/public/locales/` and rebuild the
web assets. Translate new entries rather than copying English to satisfy key
parity. `test_locale_shared_terms.py` rejects unchanged English text unless the
exact key, text and language are listed with a reason in
`cc2-control/tests/locale_shared_terms.json` (for example, product names, units
or genuinely shared terminology). Do not add entire untranslated sentences as
exceptions. Remove an exception when its text is translated. These checks do
not replace native-speaker review; preserve placeholders and the meaning of
temperature limits, warnings and confirmation steps.

```sh
cd cc2-control
make clean test CROSS= CC=gcc
```

These tests also run automatically on every pull request; a PR should be green
before it is merged. See [`docs/TESTING.md`](docs/TESTING.md) for firmware and
real-printer checks.
