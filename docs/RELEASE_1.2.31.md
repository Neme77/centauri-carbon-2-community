# CC2 Control 1.2.31 — cumulative update, display style and CC2 Assist

For recognised Community 4.4.4, Universal 07 and 07 HU installations. Supported
older panels can update directly. The full Universal 07 HU firmware remains
unchanged and includes panel 1.2.29; update Control separately afterwards.

## ⬇ Downloads · Scarica

| 📦 CC2 Control 1.2.31 | 🖥️ Display semioriginale 1.2.31 | 🧹 CC2 Assist · Windows |
| :---: | :---: | :---: |
| **[⬇ DOWNLOAD UPDATE](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Control-1.2.31-Universal.cc2update)** | **[⬇ DOWNLOAD DISPLAY KIT](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Original-Display-Style-1.2.31.zip)** | **[⬇ DOWNLOAD CC2 ASSIST](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Assist-1.2.31-Windows.zip)** |
| Signed update from **Settings → Updates** or the bell.<br>Aggiornamento firmato dal pannello o dalla campanella. | Optional original display layout.<br>Kit facoltativo: richiede prima il pannello **1.2.31**. | Cleanup, CC2 backups and native calibration backup/restore.<br>Pulizia e backup/ripristino delle calibrazioni native. |

**In evidenza:** PID del piatto con attesa **15 → 30 minuti**; **grammi residui e barra** sugli slot Canvas nel dialogo di stampa.

**Highlights:** bed PID wait **15 → 30 minutes**; **remaining grams and bar** on Canvas slot cards in the print dialog.

<details>
<summary>📚 Source code, checksums and licence · Sorgenti, verifiche e licenza</summary>

- [CC2 Control 1.2.31 — exact panel source](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Control-1.2.31-Sources.zip)
- [Cumulative update and RFID integration source](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Control-1.2.31-Integration-Sources.zip)
- [CC2 Assist — source and frozen build inputs](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/CC2-Assist-1.2.31-Sources.zip)
- [SHA-256 checksums for all release assets](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/SHA256SUMS.txt) · [Licence](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.31-V4.4.4-Universal/LICENSE.txt)

</details>

## Installation · Installazione

- **CC2-Control-1.2.31-Universal.cc2update**: signed cumulative update. Upload in
  Settings → Updates or use the update bell. Use a cold, idle printer with zero
  heater targets; pause live video and retain backups. Follow completion before
  a manual reboot. Unknown installation states stop for review.
- **CC2-Original-Display-Style-1.2.31.zip**: optional original touchscreen layout
  with Community colours, extra languages and preview/Back fixes. Install the
  matching Control update first. Extract all files, run Check, then Install only
  after PASS. Reboot manually. Restore returns to Community appearance; keep the
  same kit and backup. Windows physical install/reboot/restore/reboot verified;
  macOS/Linux launcher binding checked offline.
- **CC2-Assist-1.2.31-Windows.zip**: updated maintenance app, reviewed cleanup,
  native mesh/calibration backup and restore, and independent CC2 backups.
  Its legacy window title still says 0.7.0 private beta; the executable is the
  exact tested maintenance build. Existing FEL functions remain beta. Native
  calibration restore requires a manual idle-printer reboot to load values.

## Changes

- **Heated-bed PID calibration:** the CC2 Control console wait limit increases
  from **15 to 30 minutes**, fixing a premature timeout while a long native bed
  calibration is still running. Save PID remains an explicit operation. The
  timeout regression was validated on host and ARM with simulated durations.
- **Remaining filament in the print dialog (#459/#462):** with spool tracking
  enabled, each Canvas slot card shows its assigned spool's remaining grams
  and a bar; low remaining filament is highlighted in amber.
- **Printer name (#460):** a custom name in Appearance identifies the printer in
  the page header and browser tab, is retained in backups and is used by Spoolman.
- **Spoolman:** visible spool IDs and ID search, manual synchronization, clearer
  translated sync results, larger records, and an optional per-printer Canvas
  slot field with automatic slot assignment/removal and field creation support.
- **Themes and interface:** Ember/Rose palettes, visible selected spool cards in
  Ember (#455), plate-menu corrections, compressed page/locale delivery and
  stricter preheat input handling.
- **Printer error messages (#445):** reviewed ELEGOO text for recognised error
  codes when the printer does not supply a message, including Hungarian review.
- **Object exclusion (#468/#469):** correct cache identity and stale-state
  dispatch so selections remain bound to the current print job.
- **Updates, RFID and networking:** protected cumulative panel dispatcher and
  visible progress; distinct panel/helper process identities; synchronized native
  startup; recognised .13 network manager and DHCP handling. The update itself
  does not flash Canvas firmware.
- **Compatibility and rollback:** reversible handling of the recognised retained
  state from #461, corrected slot-directory admission, and rollback toward
  1.2.29/1.2.30 preserving the current RFID journal even if it changed after install.
- **CC2 Assist:** improved reviewed cleanup recognition and independent native
  mesh/calibration backup and restore, restricted to native user files. CC2
  configuration backup remains separate.

The rotation-distance report remains a separate investigation; this release
makes no new correction claim for it.

## Validation and limits

Existing identical ARM proofs were retained. New cases cover the changed update,
rollback-to-1.2.29/1.2.30, evolving RFID journal, retained-state and cleanup paths.
The final signed candidate was installed through the panel with progress, then
manually rebooted on the maintainer's printer; display, Wi-Fi, controls and Canvas
worked. Canvas stock restore and modified-firmware reactivation cycles were also
verified. The matching display install and restoration completed on hardware.
Native calibration backup/restore and the following manual reboot were verified
on the same printer; restoring changed data onto a fresh clean base is not a
physical result of this release.

The update preserves the current RFID journal, credentials and calibrations;
display and Assist operations do not transfer Canvas firmware. Keep all reports
and backups if a step stops. Do not remove locks/journals, bypass fingerprints or
repeat a failed write automatically. No automatic reboot is added.

The new stock/community clean-reset bases are **not included**: their physical
qualification is still pending. PR #465 is excluded from these shipped binaries.
Exact matching source archives accompany this release; the develop branch may
already contain later work. SHA256SUMS.txt identifies every release asset.

## Credits and source

Original authorship is retained. Thanks to lpgamerzockt-ops (#427, #432, #433,
#435, #438, #442, #448, #449), AJIADb9 (#460), efiten (#445), pezso92 for Hungarian
review, and all prior contributors. Remaining-filament feedback: dallenk (#459),
integration #462 by Neme77. Object-exclusion report and proposed correction:
**@jcswearingin0515-glitch**, issue #468, integrated through #469 by Neme77.
Thanks to Surfoo, beanbo, tharje, the translators and patient field testers.
Neme77 maintains integration, packaging and physical qualification. Existing
ELEGOO, OpenRFID/DnG-Crafts and other third-party acknowledgements remain in the
README and contributor history; vendor code/artwork retains its ownership.

## Italiano — novità principali

- **PID del piatto:** attesa massima nel CC2 Control da **15 a 30 minuti**, per
  evitare il falso errore di timeout quando la calibrazione nativa è ancora in
  corso. Il salvataggio dei coefficienti rimane un comando esplicito, Salva PID.
- **Filamento residuo nel dialogo di stampa (#459/#462):** con il tracciamento
  attivo, ogni scheda slot Canvas mostra i grammi rimanenti e una barra; la
  rimanenza bassa viene evidenziata in ambra.
- **Nome personalizzato della stampante (#460):** visibile nell'intestazione e
  nella scheda del browser, conservato nei backup e utilizzato anche in Spoolman.
- **Spoolman:** ID e ricerca, sincronizzazione manuale, messaggi più chiari,
  supporto a record più grandi e campo facoltativo per lo slot Canvas associato.
- **Interfaccia:** temi Ember e Rose, correzione della bobina selezionata in
  Ember, menu del piatto, pagine e traduzioni compresse e controlli del preriscaldo.
- **Errori e oggetti:** testi ELEGOO per i codici senza messaggio e correzione
  dell'identità della cache e dei comandi di esclusione oggetti (#468/#469).
- **Aggiornamento e avvio:** percorso cumulativo protetto dal pannello con
  avanzamento, distinzione dei due processi cc2-control, avvio nativo sincronizzato,
  gestione DHCP e caso della 461, con rollback verso 1.2.29/1.2.30 che conserva
  il journal RFID attuale.
- **Pulitore:** riconoscimento degli archivi qualificati, backup e ripristino delle
  sole mesh/calibrazioni native, indipendenti dal backup delle impostazioni CC2.

La correzione del timeout PID è stata verificata su host e ARM con durate simulate;
non viene presentata come una nuova prova fisica di calibrazione completa.
La PR 465 e le due nuove basi clean restano escluse dai pacchetti distribuiti.

## Italiano — istruzioni essenziali

Aggiorna il pannello dalla campanella o da Impostazioni → Aggiornamenti usando
il file .cc2update, a stampante fredda e inattiva. Conserva backup e rapporti;
riavvia manualmente soltanto dopo il completamento. Il kit display è facoltativo:
estrai tutto, esegui Check.cmd, poi Install.cmd dopo PASS e riavvia manualmente.
Restore.cmd ripristina il display Community. Il nuovo CC2 Assist aggiunge backup
e ripristino delle sole mesh/calibrazioni native, indipendenti dal backup CC2.
Le nuove basi clean originale/community non fanno parte di questa pubblicazione.
