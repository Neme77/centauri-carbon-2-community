# Chamber control on a classic CC2

The opt-in chamber shortcut is available on the two matching 532 × 300 display pairs in this branch. Existing displays keep their current menus. The ST7102 on CC2L is outside this review.

1. In CC2 Control, open **Settings → Integrations**. Enable display pop-ups and the Panda Breath page. Choose Dragon Breath firmware if applicable.
2. Save the accessory's private IPv4 address without a port. Use a reserved address on a trusted LAN. The browser-only page still supports hostnames. The touchscreen uses port 80.
3. Enable **Chamber pop-up** with the LAN code while connected, idle and cool. Supply the Dragon Breath control token if configured. The printer saves this association separately from browser preferences, outside application backups. Disable the link before changing devices. Disconnecting the shortcut does not turn the heater off.
4. Hold the chamber temperature on Home. A normal tap is unchanged. Check the reading and saved Auto target. Adjust in 1 °C steps, select Enable Auto, Apply target or Turn off, and confirm separately. Closing before confirmation discards the edit. After confirmation the request may complete even if the screen closes.
5. The screen shows one snapshot, with a new read before a change. Reopen for a newer reading. A missing acknowledgment means the result is unknown. Verify on the accessory before taking further action.

## Protocol scope

The display talks to the local CC2 Control service. Only a loopback client can request a snapshot or submit a ticket. The service validates the display pair, the popup preference and the private association. A single worker handles a bounded transaction on demand. No additional boot service or idle traffic is required. The screen receives the accessory type, temperature, Auto target, allowed maximum, state and edit flag. It never receives raw configuration or a token.

- Stock Panda Breath uses the [community-observed WebSocket protocol](https://github.com/ticfinack/panda-breath-bridge#readme). Select Auto on the accessory first. The client preserves work mode and the bed threshold. It reconnects for verification because live telemetry alone may omit settings. Stock firmware provides no atomic revision check. Avoid concurrent controllers.
- [Dragon Breath API v2](https://github.com/plastikman/DragonBreath/blob/main/docs/api-v2.md) supports Auto and Off. The client preserves the saved bed threshold and checks the device, boot identity, revision and operating state. It does not create remote heating leases. The target shown is the saved Auto setting. Actual heat depends on the device's policy and print state.
- Editing is limited to 40–60 °C and any lower reported maximum. Incompatible values, other modes, sensor problems or stale data can result in a read-only view or an unavailable message. Use the accessory’s own controls for drying, manual control, shutdown during a fault and emergency actions.
- HTTP and stock WebSocket are unencrypted. The optional Dragon token goes into a separate owner-only file on the printer. Unlinking replaces the record with an off marker. Use a dedicated token on a trusted network. Neither protocol authenticates the physical device by certificate.

## Review

Build the pairs using build45.py as in README.md. Confirm the pair digests in cc2-control/src/popup_candidates.h. Compile test_chamber.c as C11. The new accessory fixtures in cc2-control/tests/test_breath_display.py are memory-only. The browser fixture in web-src/preview/test-breath-display.mjs uses the demo with loopback responses. The private tests do not qualify physical touch input, the real radio link, thermal behavior, or release packaging.
