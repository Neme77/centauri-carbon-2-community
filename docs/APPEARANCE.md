# Browser appearance

The Appearance studio customises the CC2 Control dashboard in the browser.
Open it from the sidebar or from Settings → Appearance. The initial layout
remains Classic and existing theme and language choices are preserved.

This feature adapts the browser work from [PR #454](https://github.com/Neme77/centauri-carbon-2-community/pull/454)
by **PaperCompiler**. The printer touchscreen portion of that contribution is
kept separate. This integration does not install display artwork, change the
native GUI, require a reboot or change the printer's startup sequence.

## Themes and layouts

Choose a shipped theme or create up to eight custom palettes. The editor accepts
named colour values, with a live preview and contrast information. It does not
accept arbitrary CSS or JavaScript.

Classic retains the existing dashboard composition. Up to four layouts, including Classic,
can select, resize, reorder and accent the same dashboard widgets. Use the drag
handle or the arrow buttons to reorder them. Density, font, text size, corner
radius, spacing and animations are bounded choices.

## Profiles and sharing

Save up to six named profiles, then apply, rename, duplicate, export or delete
them. The built-in Community profile is reserved. Reset dashboard keeps the
custom libraries; Restore factory appearance clears those libraries too. Both
actions affect browser appearance only.

Export and import use versioned JSON containing appearance settings. Exports
do not include credentials, printer addresses or calibration data. Appearance
has its own export/import; the existing four-section printer backup format is
unchanged. An import checks capacity before writing. If the connection fails
mid-import, items already saved may remain; review the resulting library.

## Storage and compatibility

The server validates fields and stores `appearance.json` beside
`ui-preferences.json`, retaining the previous accepted document in
`appearance.json.bak`. Writes use a temporary file, fsync and atomic rename.
The browser caches the active appearance for reloads and synchronises settings
through the appearance API. Per-theme and per-profile endpoints keep individual
requests bounded as libraries grow. Unknown fields are not persisted; the
touchscreen section from an experimental export is ignored.

The source catalogs remain readable JSON. Production catalogs are compacted
without changing their contents to stay within the existing locale-serving
limits. Tests cover catalog content, page size and the source snapshot.
