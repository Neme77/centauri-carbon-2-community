# Community 4.5 RC R4.26 · CC2 Control 1.2.37

**Centauri Carbon 2 · Centauri Carbon 2 L (ST7102)**
ELEGOO 02.02.00.03 · SSH · [Italiano](#italiano) · [English](#english) · [SHA-256](#sha-256)

| File | Destinazione / Destination | Byte |
| --- | --- | ---: |
| `cc2_02.02.00.03_Community_4_5_R4_26_L9_RC.combo.zip.sig` | Firmware completo · Full firmware · CC2 + CC2L L9 | 238845050 |
| `CC2-SemiOriginal-Display-4.5-R4.26-1.2.37-RC.zip` | Stile opzionale · Optional style · CC2 Classic · Windows + OpenSSH | 3459599 |

## Italiano

**Verifica lo SHA-256 prima di installare.** Metti sulla chiavetta solo il file .combo.zip.sig integro. L’aggiornatore seleziona l’immagine firmata per il modello rilevato. La classica usa la grafica Community. La CC2L con il nuovo schermo ST7102 mantiene l’interfaccia originale ELEGOO.

### Preparazione e aggiornamento

1. Conferma modello e percorso di aggiornamento. La CC2L mantiene il display originale ELEGOO. Centauri 2 e Centauri 2 L non Carbon sono escluse. Se usi il display semioriginale, ripristina lo stile Community con la cartella e la ricevuta del kit precedente prima dell’aggiornamento. Se provieni da un ripristino esterno o non conosci la base, chiedi una verifica prima di proseguire.
2. Conserva sul PC i backup disponibili di rete, calibrazioni, mesh, profili e Control. L’esportazione di Control copre solo i dati dell’app. Conserva registro RFID e backup originale .44 se presenti. Fermati se una scrittura ha esito incerto, se il Canvas collegato non viene riconosciuto o se restano operazioni pendenti.
3. Verifica il file, copialo senza estrarlo nella radice di una USB FAT32 e verifica la copia. A stampante fredda e inattiva con obiettivi a zero, apri **Impostazioni → Controlla aggiornamenti → Offline Update** sul display. Le etichette possono variare. Se il file manca o viene rifiutato, fermati. Panel Update accetta solo aggiornamenti del pannello.
4. Conferma una sola volta e mantieni alimentazione e USB collegate fino al termine dell’aggiornamento e del riavvio. Il primo avvio può richiedere più tempo.
5. Apri `http://IP-STAMPANTE:8081`. Controlla versione 1.2.37, dati aggiornati, temperature, rete, calibrazioni e Canvas se collegato. Se mancano le temperature, il Canvas lampeggia senza fermarsi o Control rimane in attesa, evita di avviare stampe, riscaldamento o ulteriori tentativi. Conserva messaggi e rapporti.

### Canvas e ritorno al firmware ELEGOO

Il normale aggiornamento a Community 4.5 non richiede il ripristino del Canvas. Il registro della scheda e la lettura dei tag non attestano da soli la versione fisica del firmware Canvas.

**Prima di reinstallare il firmware ELEGOO della stampante, ripristina il firmware originale del Canvas se lo hai modificato.** Disattivare la funzione RFID non completa il ripristino. Apri **Impostazioni → Integrazioni → Firmware Canvas** in Control. Seleziona il ripristino del firmware originale del Canvas. Segui i riavvii indicati e attendi la conferma della verifica. Quando proposto, completa anche il ripristino dei file di avvio della stampante. Se il Canvas è già originale, evita di riscriverlo. Se manca una conferma, lo stato è incerto o compare `rfid_channel_fault=true`, fermati e conserva registro e backup.

**Solo CC2 classica su base 02.02.00.03.** Dopo i controlli sul Canvas, verifica i backup e ripristina lo stile Community se hai installato il kit semioriginale. La [Clean C2.1 con SSH](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/CC2-Clean-C2.1-SSH) è una variante Community per tornare all’interfaccia e ai servizi ELEGOO tramite **Offline Update**. CC2 Control non sarà più disponibile e i dati possono rimanere in memoria. Sono escluse CC2L e Centauri 2 e 2 L non Carbon. Leggi la [guida dedicata](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Clean-C2.1-SSH/CC2-Clean-C2.1-IT-EN.txt) prima di procedere.

### Display semioriginale

Solo per la CC2 classica. Prima verifica il funzionamento della grafica Community sulla R4.26. Estrai lo ZIP separato sul PC e leggi `README-FIRST.txt`. Conserva la cartella e la ricevuta per il ripristino. Questa coppia di file del display è stata verificata sul PC. Manca una prova fisica del kit sulla R4.26.

Esegui prima `Check.cmd`. Procedi con `Install.cmd` solo se il controllo è superato e riconosci la stampante. Per tornare allo stile Community usa `Restore.cmd` dalla stessa cartella. In caso di STOP conserva il rapporto e fermati.

## English

**Verify the SHA-256 before installation.** Put only the intact .combo.zip.sig file on the USB drive. The updater selects the signed image for your printer. Classic CC2 uses the Community display. CC2L with the newer ST7102 keeps the original ELEGOO interface.

### Prepare and update

1. Confirm the model and upgrade path. CC2L keeps its original ELEGOO touchscreen. Non-Carbon Centauri 2 and Centauri 2 L printers are excluded. If you use the optional display style, restore the standard Community graphics using the previous kit folder and receipt first. If you used another recovery method or the installed base is uncertain, ask for a compatibility check.
2. Keep available backups of network settings, calibration, meshes, profiles and Control on the PC. Control exports only its own application data. Keep the RFID journal and original .44 backup if present. Stop if a write has an uncertain outcome, the attached Canvas is unrecognized or an operation remains pending.
3. Check the digest, copy the intact file to the root of a FAT32 USB drive, then verify the copy. With the printer idle and cool and targets at zero, open **Settings → Check for updates → Offline Update** on the touchscreen. Labels may vary. Stop if the file is missing or rejected. Panel Update accepts panel updates only.
4. Confirm once. Keep power and USB connected through the update and reboot. The first boot may take longer.
5. Open `http://PRINTER-IP:8081`. Check version 1.2.37, live telemetry, temperatures, network, calibration and Canvas if attached. If temperatures are missing, the Canvas keeps flashing or Control remains pending, avoid printing, heating or retrying. Keep messages and reports.

### Canvas and return to ELEGOO firmware

Normal Community 4.5 upgrades do not require a Canvas restore. Neither the host record nor successful tag reads establish which firmware is physically installed on the Canvas.

**Before reinstalling ELEGOO printer firmware, restore the original Canvas firmware if modified.** Disabling RFID alone leaves the modified firmware in place. In Control, open **Settings → Integrations → Canvas firmware**, select the original Canvas firmware restore, follow the indicated restarts and wait for verification. Complete the printer startup file restore when offered. Avoid rewriting an already original Canvas. If confirmation is missing, the state is uncertain or `rfid_channel_fault=true` appears, stop and retain the journal and backups.

**Classic CC2 on base 02.02.00.03 only.** After checking Canvas, verify your backups and restore the Community style if you installed the optional display kit. [Clean C2.1 with SSH](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/CC2-Clean-C2.1-SSH) is a custom Community image that returns the printer to the ELEGOO interface and services via **Offline Update**. CC2 Control will be unavailable and data may remain on disk. The CC2L and non-Carbon models are excluded. Read the [dedicated guide](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Clean-C2.1-SSH/CC2-Clean-C2.1-IT-EN.txt) first.

### Optional semi-original display

Classic CC2 only. Verify normal operation on the R4.26 Community graphics first. Extract the separate ZIP on the PC and read `README-FIRST.txt`. Keep the folder and receipt for restoration. The display pair has been checked on a PC. Hardware validation of this exact R4.26 kit is pending.

Run `Check.cmd` first. Use `Install.cmd` only after the check passes and you confirm the printer identity. To return to Community style run `Restore.cmd` from the same folder. On STOP, keep the report and halt.

## Verifiche / Validation

- **CC2** · Neme77 ha confermato installazione, LAN e Z manuale. Mancano dati separati per direzione e ampiezza del passo. / Neme77 confirmed installation, LAN and manual Z. Individual step sizes and directions were not recorded separately.
- **CC2L L9** · Verificata offline. Manca il riscontro fisico su questa revisione. / Verified offline. Hardware confirmation is pending on this revision.
- **Display CC2** · I file del kit sono stati controllati sul PC. / This exact kit has only been checked offline.

## SHA-256

PowerShell · dalla cartella dei file / from the download folder

~~~powershell
Get-FileHash -Algorithm SHA256 -LiteralPath '.\cc2_02.02.00.03_Community_4_5_R4_26_L9_RC.combo.zip.sig'
Get-FileHash -Algorithm SHA256 -LiteralPath '.\CC2-SemiOriginal-Display-4.5-R4.26-1.2.37-RC.zip'
~~~

~~~text
b01cc05cfa53c9fbf62f06f90ab2b630c4fe4d7d89b33626cf319de41792e1d5  cc2_02.02.00.03_Community_4_5_R4_26_L9_RC.combo.zip.sig
a4c75cd13f23335c800ee43dff8d6ce1bae992fad43cac2afb0243f0ff3feee2  CC2-SemiOriginal-Display-4.5-R4.26-1.2.37-RC.zip
~~~
