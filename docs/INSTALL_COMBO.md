# Community 4.5 Stable Edition Revision 2 · CC2 Control 1.2.47

**Centauri Carbon 2 · Centauri Carbon 2 L (ST7102)**
ELEGOO 02.02.00.03 · SSH · [Italiano](#italiano) · [English](#english) · [SHA-256](#sha-256)

> [!IMPORTANT]
> Use only files published for this edition in [Releases](https://github.com/Neme77/centauri-carbon-2-community/releases). If a file is missing, wait for publication.
> Usa solo i file pubblicati per questa edizione in [Releases](https://github.com/Neme77/centauri-carbon-2-community/releases). Se un file manca, attendi la pubblicazione.

| File | Destinazione / Destination | Byte |
| --- | --- | ---: |
| `cc2_02.02.00.03_Community_4_5_Stable_Edition_Rev2_1_2_47.combo.zip.sig` | Firmware completo · Full firmware · CC2 + CC2L | 241056944 |
| `CC2-SemiOriginal-Display-4.5-Stable-Rev2-1.2.47.zip` | Opzionale · Optional · Classic CC2 · Windows + OpenSSH | 3479380 |
| `CC2-Control-1.2.47-Rev2-source.zip` | Sorgenti di Control · Control sources · PC | 10994762 |
| `CC2-Assist-V7.5.0-Rev2-1.2.47-Windows-x64.zip` | Strumento separato · Standalone tool · Windows x64 | 335284824 |

## Italiano

**Scegli il Combo Rev2_1_2_47.** Il collegamento locale di ElegooSlicer via IP e codice LAN con account ELEGOO attivo richiede la nuova base. Per le operazioni SSH usa Assist 7.5.0 Rev2. Le impronte in fondo alla guida valgono solo per i pacchetti originali della .47. Per i pacchetti aggiornati di Assist e del display usa lo SHA-256 accanto al rispettivo download. Anche la prima build di prova indica 1.2.47. I file possono avere lo stesso nome.

**Verifica lo SHA-256 prima di installare.** Metti sulla chiavetta solo il file .combo.zip.sig integro. L’aggiornatore seleziona l’immagine firmata per il modello rilevato. La classica usa la grafica Community. La CC2L con il nuovo schermo ST7102 mantiene l’interfaccia originale ELEGOO.

**Hai già la Community 4.5 RC R4.26?** Su entrambi i modelli puoi installare direttamente il Combo Stable. Non servono la Clean o un aggiornamento intermedio del pannello. Fai prima il backup. Sulla classica con il kit semioriginale, ripristina la grafica Community prima di aggiornare. Completa eventuali operazioni Canvas in sospeso.

Da Stable 1.2.45 o 1.2.46 e dalle basi Community o Clean SSH compatibili puoi passare direttamente al Combo Revision 2. Anche con il pannello privato 1.2.47 serve il Combo completo. Se hai una base personalizzata o non identificata, chiedi una verifica prima di installare.

### Preparazione e aggiornamento

1. Conferma modello e percorso di aggiornamento. La CC2L mantiene il display originale ELEGOO. Centauri 2 e Centauri 2 L non Carbon sono escluse. Se usi il display semioriginale, ripristina lo stile Community con la cartella e la ricevuta del kit precedente prima dell’aggiornamento. Se provieni da un ripristino esterno o non conosci la base, chiedi una verifica prima di proseguire.
2. Conserva sul PC i backup disponibili di rete, calibrazioni, mesh, profili e Control. L’esportazione di Control copre solo i dati dell’app. Conserva registro RFID e backup originale .44 se presenti. Fermati se una scrittura ha esito incerto, se il Canvas collegato non viene riconosciuto o se restano operazioni pendenti.
3. Verifica il file, copialo senza estrarlo nella radice di una USB FAT32 e verifica la copia. A stampante fredda e inattiva con obiettivi a zero, apri **Impostazioni → Controlla aggiornamenti → Offline Update** sul display. Le etichette possono variare. Se il file manca o viene rifiutato, fermati. Panel Update accetta solo aggiornamenti del pannello.
4. Conferma una sola volta e mantieni alimentazione e USB collegate fino al termine dell’aggiornamento e del riavvio. Il primo avvio può richiedere più tempo.
5. Apri `http://IP-STAMPANTE:8081`. Controlla versione 1.2.47, dati aggiornati, temperature, rete, calibrazioni e Canvas se collegato. Se mancano le temperature, il Canvas lampeggia senza fermarsi o Control rimane in attesa, evita di avviare stampe, riscaldamento o ulteriori tentativi. Conserva messaggi e rapporti.

### Canvas e ritorno al firmware ELEGOO

Il normale aggiornamento a Community 4.5 non richiede il ripristino del Canvas. Il registro della scheda e la lettura dei tag non attestano da soli la versione fisica del firmware Canvas.

**Prima di reinstallare il firmware ELEGOO della stampante, ripristina il firmware originale del Canvas se lo hai modificato.** Disattivare la funzione RFID non completa il ripristino. Apri **Impostazioni → Integrazioni → Firmware Canvas** in Control. Seleziona il ripristino del firmware originale del Canvas. Segui i riavvii indicati e attendi la conferma della verifica. Quando proposto, completa anche il ripristino dei file di avvio della stampante. Se il Canvas è già originale, evita di riscriverlo. Se manca una conferma, lo stato è incerto o compare `rfid_channel_fault=true`, fermati e conserva registro e backup.

**Solo CC2 classica su base 02.02.00.03.** Dopo i controlli sul Canvas, verifica i backup e ripristina lo stile Community se hai installato il kit semioriginale. La [Clean C2.1 con SSH](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/CC2-Clean-C2.1-SSH) è una variante Community per tornare all’interfaccia e ai servizi ELEGOO tramite **Offline Update**. CC2 Control non sarà più disponibile e i dati possono rimanere in memoria. Sono escluse CC2L e Centauri 2 e 2 L non Carbon. Leggi la [guida dedicata](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Clean-C2.1-SSH/CC2-Clean-C2.1-IT-EN.txt) prima di procedere.

**Solo CC2L con display ST7102.** Per tornare ai servizi ELEGOO con SSH usa il [pacchetto dedicato CC2L Clean SSH C2.1](INSTALL_CLEAN_CC2L.md#italiano). Verifica il modello e la base di partenza. Nella [#522](https://github.com/Neme77/centauri-carbon-2-community/issues/522#issuecomment-8101839265) la prova è partita da R4.24 L7. Il passaggio diretto dalla Stable 1.2.47 alla Clean resta da confermare.

### Display semioriginale

[Kit originale per la sola 1.2.47](https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-Stable-Rev2-1.2.47/CC2-SemiOriginal-Display-4.5-Stable-Rev2-1.2.47.zip) · [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-Stable-Rev2-1.2.47/CC2-SemiOriginal-Display-4.5-Stable-Rev2-1.2.47.zip.sha256.txt) · [Kit aggiornato per 1.2.48 e 1.2.47](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.48-45SE/CC2-SemiOriginal-Display-4.5-Rev2-1.2.47-1.2.48.zip) · [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.48-45SE/CC2-SemiOriginal-Display-4.5-Rev2-1.2.47-1.2.48.zip.sha256.txt)

**Hai già installato il kit originale della Revision 2 sulla 1.2.47?** Lascia lo stile semioriginale installato per il Panel Update. Conserva la cartella originale con `printer-stage.json` e il backup sulla stampante. Per tornare allo stile Community dopo il passaggio alla 1.2.48, estrai il nuovo kit in una cartella separata. Copiaci solo `printer-stage.json` dal vecchio kit. Verifica che l’IP sia ancora quello della stessa stampante. A macchina fredda e inattiva usa **solo Restore.cmd**. Con la vecchia ricevuta evita Check e Install. Se manca la ricevuta o il backup, fermati.

**Nuova installazione dello stile**

Solo per la CC2 classica. Verifica prima il funzionamento della grafica Community sulla Stable Edition. Il kit richiede anche il programma di stampa e Control della versione indicata. Non riutilizzare un installatore precedente. Estrai lo ZIP separato sul PC e leggi `README-FIRST.txt`. Conserva la cartella e la ricevuta per il ripristino.

Esegui prima `Check.cmd`. Procedi con `Install.cmd` solo se il controllo è superato e riconosci la stampante. Per tornare allo stile Community usa `Restore.cmd` dalla stessa cartella. In caso di STOP conserva il rapporto e fermati.

### Aggiornamenti del pannello e Assist

Il Combo include Control 1.2.47. La campanella segnala il [Panel Update 1.2.48](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/CC2-Control-1.2.48-45SE) compatibile con il modello. Download e installazione richiedono conferma. Per la .48 scarica il [nuovo Assist 7.5.0 per .47 e .48](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/CC2-Assist-7.5.0-Rev2-1.2.48). Le impronte del Combo in fondo a questa guida riguardano il set originale .47.

**CC2 Assist 7.5.0 per Windows x64** è separato dal Combo. Verifica lo ZIP, estrailo in una nuova cartella e leggi `READ-FIRST-IT-EN.txt`. Controlla l’impronta dell’eseguibile. Scegli il modello fisico e una cartella privata per i backup della stampante. Fermati se cambia la chiave SSH.

- **F1 → Verifica file** controlla un pacchetto sul PC. **Firmware 4.5 → Controlla sorgente attuale** legge via SSH la base e la versione del pannello. Un aggiornamento separato può cambiare il pannello attivo.
- Attendi che la stampante sia fredda e inattiva con obiettivi a zero, coda vuota e nessuna operazione pendente. Su CC2 scegli **Pulizia → Salva vecchi archivi**. Su CC2L scegli **Piatti · CC2L → Salva archivi**.
- `ARCHIVES_VERIFIED_NO_DELETION` conferma la copia senza cancellazioni. Controlla `targets.txt` e `anomalie.txt`. Solo se vuoi rimuovere tutte le voci ammesse, nella stessa sessione scegli **Pulisci archivi salvati** su CC2 o **Pulisci salvati** su CC2L e conferma.
- Conserva il backup sul PC. Attendi `REVIEWED_ARCHIVES_CLEANUP_COMPLETE`. Con pulsante disabilitato, STOP, HOLD o errore conserva il rapporto e fermati. Non ripetere una pulizia dall’esito incerto.

**Ripristino del Canvas originale con Stable 1.2.47 Rev2**

Lascia CC2 Control attivo sulla stampante. Tieni a disposizione il pannello per le conferme e per la riconciliazione. Su CC2 apri **SSH e backup**, su CC2L **Piatti · CC2L**. Imposta la connessione e la cartella sul PC. Conferma che la stampante è inattiva e non ci sono operazioni RFID o aggiornamenti in corso.

Apri **Canvas → Controlla Canvas**. Assist verifica modello, sessione, registro e backup originale. Se vuoi solo controllare lo stato, fermati qui. Nessun firmware viene trasferito in questa fase. La lettura non certifica il contenuto fisico della memoria.

Se il controllo mostra il codice 125, fermati e conserva il rapporto. Lascia invariati i permessi. Assist riconosce la configurazione ELEGOO di `/opt` con permessi `0775` e proprietario e gruppo `root`. Verifica anche il montaggio di UDISK e mantiene i controlli sulle sottocartelle.

1. Solo se vuoi rimuovere la modifica RFID e Assist conferma la fase 5, a stampante fredda e inattiva spunta la conferma, seleziona **Ripristina Canvas .44** entro tre minuti e conferma una volta. Mantieni alimentazione e connessione. Non avviare altre operazioni.
2. Attendi l’esito positivo di fase 7 prima del riavvio manuale. Lascia completare a Control la verifica. Poi torna in Assist e controlla lo stato.
3. In fase 8 conferma separatamente **Ripristina avvio originale** in Control se Assist non mostra questa azione. Segui una sola procedura. Quando è richiesto, riavvia manualmente. Se dopo il riavvio resta la fase 9, conserva registro e backup e usa **Riconcilia RFID** in Control. Archivia il marcatore solo se Control verifica la migrazione e lo propone. Segui le indicazioni di riavvio. La fase 10 conferma la chiusura del ripristino software, senza rilettura fisica della flash.
4. Se l’esito è incerto o la connessione cade, non ripetere il trasferimento e non riavviare. Usa solo **Leggi stato Canvas** o riapri la stessa operazione da **Apri operazione Canvas**.

## English

**Choose the Rev2_1_2_47 Combo.** Connecting ElegooSlicer by IP and LAN code while signed in to ELEGOO requires the updated firmware base for this fix. Use Assist 7.5.0 Rev2 for Stable SSH operations. The checksums below cover the original .47 packages only. Verify updated Assist and display kits against the SHA-256 linked next to each download. The earlier test build also reports 1.2.47 and may use identical filenames.

**Verify the SHA-256 before installation.** Put only the intact .combo.zip.sig file on the USB drive. The updater selects the signed image for your printer. Classic CC2 uses the Community display. CC2L with the newer ST7102 keeps the original ELEGOO interface.

**Already on Community 4.5 RC R4.26?** Install this full Combo directly on either model. Skip Clean and any intermediate Panel Update. Back up first. On a classic CC2 with the optional semi-original kit, restore the Community display before upgrading. Resolve any pending Canvas operation first.

Upgrade directly from Stable 1.2.45 or 1.2.46 and compatible Community or Clean SSH builds. The private 1.2.47 panel also needs the full Revision 2 Combo. Ask for a compatibility check before upgrading a customized or unidentified base.

### Prepare and update

1. Confirm the model and upgrade path. CC2L keeps its original ELEGOO touchscreen. Non-Carbon Centauri 2 and Centauri 2 L printers are excluded. If you use the optional display style, restore the standard Community graphics using the previous kit folder and receipt first. If you used another recovery method or the installed base is uncertain, ask for a compatibility check.
2. Keep available backups of network settings, calibration, meshes, profiles and Control on the PC. Control exports only its own application data. Keep the RFID journal and original .44 backup if present. Stop if a write has an uncertain outcome, the attached Canvas is unrecognized or an operation remains pending.
3. Check the digest, copy the intact file to the root of a FAT32 USB drive, then verify the copy. With the printer idle and cool and targets at zero, open **Settings → Check for updates → Offline Update** on the touchscreen. Labels may vary. Stop if the file is missing or rejected. Panel Update accepts panel updates only.
4. Confirm once. Keep power and USB connected through the update and reboot. The first boot may take longer.
5. Open `http://PRINTER-IP:8081`. Check version 1.2.47, live telemetry, temperatures, network, calibration and Canvas if attached. If temperatures are missing, the Canvas keeps flashing or Control remains pending, avoid printing, heating or retrying. Keep messages and reports.

### Canvas and return to ELEGOO firmware

Normal Community 4.5 upgrades do not require a Canvas restore. Neither the host record nor successful tag reads establish which firmware is physically installed on the Canvas.

**Before reinstalling ELEGOO printer firmware, restore the original Canvas firmware if modified.** Disabling RFID alone leaves the modified firmware in place. In Control, open **Settings → Integrations → Canvas firmware**, select the original Canvas firmware restore, follow the indicated restarts and wait for verification. Complete the printer startup file restore when offered. Avoid rewriting an already original Canvas. If confirmation is missing, the state is uncertain or `rfid_channel_fault=true` appears, stop and retain the journal and backups.

**Classic CC2 on base 02.02.00.03 only.** After checking Canvas, verify your backups and restore the Community style if you installed the optional display kit. [Clean C2.1 with SSH](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/CC2-Clean-C2.1-SSH) is a custom Community image that returns the printer to the ELEGOO interface and services via **Offline Update**. CC2 Control will be unavailable and data may remain on disk. The CC2L and non-Carbon models are excluded. Read the [dedicated guide](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Clean-C2.1-SSH/CC2-Clean-C2.1-IT-EN.txt) first.

**CC2L with the ST7102 display only.** To return to ELEGOO services with SSH, use the [separate CC2L Clean SSH C2.1 package](INSTALL_CLEAN_CC2L.md#english). Check your model and starting base. The [#522 trial](https://github.com/Neme77/centauri-carbon-2-community/issues/522#issuecomment-8101839265) started on R4.24 L7. A direct transition from Stable 1.2.47 to Clean remains unconfirmed.

### Optional semi-original display

[Original kit for 1.2.47 only](https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-Stable-Rev2-1.2.47/CC2-SemiOriginal-Display-4.5-Stable-Rev2-1.2.47.zip) · [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-Stable-Rev2-1.2.47/CC2-SemiOriginal-Display-4.5-Stable-Rev2-1.2.47.zip.sha256.txt) · [Updated kit for 1.2.48 and 1.2.47](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.48-45SE/CC2-SemiOriginal-Display-4.5-Rev2-1.2.47-1.2.48.zip) · [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.48-45SE/CC2-SemiOriginal-Display-4.5-Rev2-1.2.47-1.2.48.zip.sha256.txt)

**Already using the original Revision 2 kit on 1.2.47?** Leave the semi-original style installed for the Panel Update. Keep the original kit folder, its `printer-stage.json` and the backup on the printer. To return to Community style after updating to 1.2.48, extract the new kit into a fresh folder. Copy only `printer-stage.json` from the old kit into that folder. Confirm the IP still belongs to the same printer. With the printer cool and idle, use **Restore.cmd only**. Never run Check or Install with the old receipt. Stop if the receipt or backup is missing.

**Fresh style installation**

Classic CC2 only. First confirm that the Community display works on Stable Edition. The installer checks the printer software and Control build as well as the graphics. Choose the kit for the installed Control version. Extract it on the PC and read `README-FIRST.txt`. Keep the folder and receipt for restoration.

Run `Check.cmd` first. Use `Install.cmd` only after the check passes and you confirm the printer identity. To return to Community style run `Restore.cmd` from the same folder. On STOP, keep the report and halt.

### Panel updates and Assist

The Combo includes Control 1.2.47. The bell announces the [1.2.48 Panel Update](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/CC2-Control-1.2.48-45SE) for your model. You confirm download and installation. For .48 use the [updated Assist 7.5.0 for .47 and .48](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/CC2-Assist-7.5.0-Rev2-1.2.48). The Combo checksums at the end of this guide cover the original .47 set.

**CC2 Assist 7.5.0 for Windows x64** is separate from the Combo. Verify the ZIP, extract it to a new folder and read `READ-FIRST-IT-EN.txt`. Check the executable checksum. Select the physical model and a private backup folder for this printer. Stop if the SSH host key changes.

- **F1 → Check file** checks a package on the PC. **Firmware 4.5 → Check current source** reads the firmware base and panel version over SSH. A separate update may have changed the active panel.
- Wait for a cold, idle printer with all heater targets at zero, an empty queue and no pending operations. On CC2 choose **Cleanup → Back up old archives**. On CC2L choose **Plates · CC2L → Save archives**.
- `ARCHIVES_VERIFIED_NO_DELETION` confirms the backup without deleting anything. Review `targets.txt` and `anomalie.txt`. Only if you want to delete all eligible items, choose **Clean backed-up archives** on CC2 or **Clean saved** on CC2L in the same session and confirm.
- Keep the PC backup. Wait for `REVIEWED_ARCHIVES_CLEANUP_COMPLETE`. If the button stays disabled or you see STOP, HOLD or an error, keep the report and stop. Never retry a cleanup with an uncertain outcome.

**Restore the original Canvas on Stable 1.2.47 Rev2**

Keep CC2 Control running on the printer. Keep the panel available for confirmations and reconciliation. On CC2 open **SSH & backup**. On CC2L open **Plates · CC2L**. Set up the connection and the PC folder. Confirm the printer is idle with no RFID operation or update in progress.

Open **Canvas → Check Canvas**. Assist checks the model, session, journal and original backup. If you only want to check the status, stop here. No firmware is transferred at this stage. The check cannot verify the physical contents of the flash.

If the check returns code 125, stop and keep the report. Leave permissions unchanged. Assist recognizes the ELEGOO `/opt` directory with mode `0775` when both owner and group are `root`. It also checks the UDISK mount and keeps all checks on subdirectories.

1. Only if you want to remove the RFID modification and Assist confirms phase 5, wait for a cold, idle printer, tick the confirmation, choose **Restore Canvas .44** within three minutes and confirm once. Keep power and the connection on. Do not start other operations.
2. Wait for a successful phase 7 result before rebooting manually. Give Control time to verify the result. Then check the state in Assist.
3. At phase 8, confirm **Restore original startup** separately. If Assist does not offer this action, use Control. Follow one procedure only. Reboot manually when prompted. If phase 9 remains after reboot, keep the journal and backup and use **Reconcile RFID** in Control. Archive the marker only if Control verifies the migration and offers this action. Follow its reboot prompt. Phase 10 confirms software completion without a physical flash readback.
4. If the connection drops or the outcome is uncertain, do not repeat the transfer or reboot. Use **Read Canvas status** only, or reopen the same operation with **Open Canvas operation**.

## SHA-256

**Original Revision 2 files (1.2.47) only · Solo file originali della Revision 2 (1.2.47)**

[Assist 7.5.0 · 1.2.47 + 1.2.48](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Assist-7.5.0-Rev2-1.2.48/CC2-Assist-V7.5.0-Rev2-1.2.47-1.2.48-Windows-x64.zip) · [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Assist-7.5.0-Rev2-1.2.48/CC2-Assist-V7.5.0-Rev2-1.2.47-1.2.48-Windows-x64.zip.sha256.txt) · [Display · CC2 · 1.2.47 + 1.2.48](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.48-45SE/CC2-SemiOriginal-Display-4.5-Rev2-1.2.47-1.2.48.zip) · [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.48-45SE/CC2-SemiOriginal-Display-4.5-Rev2-1.2.47-1.2.48.zip.sha256.txt)

---

`CC2-Assist-V7.5.0.exe` · SHA-256 · `de6a022a59763666f5d962d4bde5b8dbd1ab58cf5c5164d1113be91e61c527ad`

PowerShell · dalla cartella dei file, per il solo file scelto / in the downloads folder, for the selected file only

~~~powershell
Get-FileHash -Algorithm SHA256 -LiteralPath '.\cc2_02.02.00.03_Community_4_5_Stable_Edition_Rev2_1_2_47.combo.zip.sig'
~~~

~~~text
04296720d6a2de16816f608b3443bdfa6c3e7281d56dd7cf95752a5db41d5f10  cc2_02.02.00.03_Community_4_5_Stable_Edition_Rev2_1_2_47.combo.zip.sig
a2f6ce3c27b50c4a8ebfe4f1230c26a59e7f56d32be900638247329b64af5292  CC2-SemiOriginal-Display-4.5-Stable-Rev2-1.2.47.zip
5eb15d3ff7c61b3304655ca1b4b1ad2520cdfd707d2209f5642321ad6a1406ba  CC2-Control-1.2.47-Rev2-source.zip
c4ac0adfe91b5f21dfe1e56b6ce3bace8da7fe545da945bc6dae044e2e072778  CC2-Assist-V7.5.0-Rev2-1.2.47-Windows-x64.zip
~~~
