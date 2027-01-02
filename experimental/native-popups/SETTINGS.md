# Restart from the physical display

The classic 532 × 300 Community and semi-original layouts share a scrollable Settings list. Open Settings, scroll to the end and choose **Restart printer**. Close or tap outside to cancel. A separate confirmation expires after 25 seconds. The nozzle and plate preference does not affect this row.

The screen calls the existing local CC2 Control idle restart API. The first request cannot launch a restart. A second tap consumes the token. The panel checks printer state again before launch. A pending request can still be refused. A lost response is never retried automatically.

## Linked spools (classic CC2, opt-in)

Define `NUI_LINKED_SPOOLS` alongside `NUI_45` to add **Linked spools** to Settings.
The default build and the material editor are unchanged. This source is for
review against 4.5 Rev 2 and Control 1.2.48. It has not been tested on hardware.

![Linked spools with two synthetic entries](linked-spools.svg)

Host preview from the simulated widget tree. Font metrics are approximate.
Each card shows the Spoolman ID, brand, product (or material if unnamed),
colour and rounded grams from Control's local inventory. This may differ from the live
Spoolman weight. Previous and Next fetch two entries at a time. Reload returns
to the first page. There is no background polling, assignment or consumption
action.

The popup reads [Control's linked spool list](../../cc2-control/docs/API.md)
with the existing local HTTP client. A protected panel can refuse this request.
The popup then hides both cards and directs the user to the web panel.
It does not collect credentials or bypass authentication.

Run the host checks from this directory with a C11 compiler.

```sh
for t in test_linked_spools test_restart test_nui; do
    cc -std=c11 -O2 -Wall -Wextra -Werror "$t.c" -o "/tmp/$t" && "/tmp/$t" || exit 1
done
```

## Private review

Build each matching pair using build45.py and the corresponding supported inputs. The Settings view now delegates to the original show function and appends one button to the live LVGL list. Existing displays remain recognized by Control. This source change alone does not replace a running GUI. No CC2L or unmodified ELEGOO binary is selected.

Compile test_restart.c with a C11 compiler and run the test executable on the host. It uses simulated LVGL and loopback responses. Verify row geometry, scrolling, localization and the two-step interaction on hardware before release. No firmware or display installation is included.
