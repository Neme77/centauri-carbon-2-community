# Restart from the physical display

The classic 532 × 300 Community and semi-original layouts share a scrollable Settings list. Open Settings, scroll to the end and choose **Restart printer**. Close or tap outside to cancel. A separate confirmation expires after 25 seconds. The nozzle and plate preference does not affect this row.

The screen calls the existing local CC2 Control idle restart API. The first request cannot launch a restart. A second tap consumes the token. The panel checks printer state again before launch. A pending request can still be refused. A lost response is never retried automatically.

## Private review

Build each matching pair using build45.py and the corresponding supported inputs. The Settings view now delegates to the original show function and appends one button to the live LVGL list. Existing displays remain recognized by Control. This source change alone does not replace a running GUI. No CC2L or unmodified ELEGOO binary is selected.

Compile test_restart.c with a C11 compiler and run the test executable on the host. It uses simulated LVGL and loopback responses. Verify row geometry, scrolling, localization and the two-step interaction on hardware before release. No firmware or display installation is included.
