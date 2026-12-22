# External spool in the native end routine

Experimental opt-in component for [#528](https://github.com/Neme77/centauri-carbon-2-community/issues/528), reported by **matefon**. This review source targets the Community 02.02.00.03 controller shared by the R4.21 classic and L4 profiles. Build inputs are pinned in `prepare.py`. The candidate includes the panel observations only. The signed images keep
the current cleanup implementation. The launcher checks the reactor digest
and the RFID recovery profile checks the launcher digest. Requalify the
entire chain and migration from previously active profiles before enabling
the native module.

## What qualifies

The case under review is an external spool feeding the toolhead directly while the external FDS remains electrically connected and empty. The printer's device thread selects either the external FDS handler or the Canvas handler. A failed Canvas may give way to the FDS handler. Sampling only the device state at cleanup would miss that change.

1. Observe the actual FDS read result before the stock grace counter. Require two successful pre-open replies, FDS mode, FDS connected and empty, no connected Canvas and channel −1. A response gap over two seconds invalidates continuity. That limit is a conservative implementation choice. The controller normally waits 100 ms between polls.
2. Bind this evidence to a new generation only after the actual VirtualSD file selection has returned. Check the same VirtualSD, PrintStats and dispatch owners after a successful start. A fresh start must begin at zero. A resume after a pause needs a fresh post-resume observation. A power recovery stays on stock behaviour.
3. Invalidate the current job on a failed read, a gap, device change, any Canvas poll, a tray, a mapping or mode command, a Canvas load, switch or unload, a missed callback or competing open. A job that loses eligibility cannot recover it from later samples. Reset and finish retire it. The device callback never waits on the print dispatcher.
4. Only after all three stock FDS cleanup predicates have passed, check the exact synchronous call from the SD file through G180 and its S9 template to the residual command. Check the original vector, line index, open owner, live empty map and current device. One eligible call takes the original no-cleanup branch. Every other case retains the native decision. No cleanup request is sent from CC2 Control.

The hardware observations establish the source conservatively. They do not prove the physical filament path. For example, an empty FDS with no successful reads, a sensor that detected filament earlier in the print, a connected Canvas with an external selection, and a modified S9 template all keep the original behaviour. The firmware does not change the filament detection setting. It does not infer a source from the plate name, a panel request, a USB file name or the absence of a link.

## Integration

| Boundary | Binding |
|---|---|
| FDS / Canvas | Return from the existing FDS read and entry into the other device handler. No additional device request. |
| File lifecycle | Returns from set_current_file and note_start, with pause, finish and reset callbacks. |
| Canvas changes | Mode and map commands, load, switch and unload. All continue into their original methods. |
| S9 | True branch inside the residual method. No new work in the per-line G-code loop. |
| Scope | The return sites and fixed ARM frame layout identify the two dispatchers, the nested template and the active SD line. Any mismatch retains cleanup. No scope survives an exception. |

The file can originate from the touchscreen, the slicer or the panel. The system observes the file at the common consumer. A copied file that never reaches a successful open cannot acquire authority. The displayed panel evidence and the experimental producer contract do not grant permission to skip cleaning.

The adapter contains no polling loop, file writes, threads, logging, motion, RFID actions or network operations. It uses the existing controller clock. The 13 additional bindings are checked together before activation and the residual decision is registered last. The existing reactor still owns memory protection and the original startup controls. Each additional callback restores the displaced instructions or rejoins the same stock conditional branch. An executable with different code or a new stack layout needs independent review.

## Offline build

Use the repository's ARM hard-float compiler and the two local inputs. A private working directory receives a derived copy of the 2203 reactor sources. The inputs and repository snapshots stay unchanged.

```sh
python3 -I -B prepare.py "$LOCAL_CONTROLLER" "$LOCAL_PRINTER_CFG" "$NEW_REVIEW_MODULE"
```

This produces an unstripped review library only. Its digest differs from the frozen reactor. A future separate firmware build must admit its own component hashes throughout the launcher and update chain. Never copy this library onto a running system. A Panel Update cannot deliver it.

## Verification boundary

`test_arm.py` accepts the controller, configuration and unstripped module in that order. It requires Python, pyelftools and Unicorn. It can also use an ARM test ELF linked from the same C and assembly sources. Only run new cases for the current review.

The fixture runs the ARM entries, real call instructions and frame prologues, three vendor FDS predicates and the final branch. It supplies sensor replies, object data, the parsed command vector and time, and stops before execution of the cleanup body. This leaves real sensor timing, the full parser, constructor ordering, shared-library deployment, motion and both physical printers unverified. Keep these separate from offline evidence. No change to R4.21, Canvas firmware, RFID, manual cleaning, unloading, parking or bed mesh is required.
