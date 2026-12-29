# CC2L Clean SSH C2.1

**Centauri Carbon 2 L · ELEGOO ST7102 · 02.02.00.03**

[Italiano](#italiano) · [English](#english) · [Releases](https://github.com/Neme77/centauri-carbon-2-community/releases)

`cc2l_eeb001_02.02.00.03_CLEAN_SSH_C2_1_REVIEW.zip.sig`  
120 506 416 byte / bytes  
SHA-256 `5038766675aa746e8e4834e255f97a9035599c1cbf835e08b5e0709f5237b238`

## Italiano

**Solo per la Centauri Carbon 2 L con display originale ST7102.** La CC2 classica usa un altro file. Sono escluse le Centauri 2 e 2 L non Carbon. Scegli la Clean solo per tornare all’interfaccia e ai servizi ELEGOO mantenendo SSH. Per usare CC2 Control scegli il Combo Community.

Questa immagine personalizzata dalla Community lascia attivo SSH. Dopo l’aggiornamento CC2 Control sulla porta 8081 e le estensioni di rete Community non saranno più disponibili. Le impostazioni e altri dati possono rimanere nella memoria della stampante. Limita SSH a una rete locale fidata.

### Prima della scelta

- Nella [#522](https://github.com/Neme77/centauri-carbon-2-community/issues/522#issuecomment-8101839265) **wannabe1st** ha installato questa Clean partendo da Community R4.24 L7 con Canvas originale. Ha poi [reinstallato Community R4.26 L9](https://github.com/Neme77/centauri-carbon-2-community/issues/522#issuecomment-8102308748). Il passaggio diretto dalla Stable 1.2.46 alla Clean non è stato confermato da quella prova. Per una base diversa o sconosciuta chiedi conferma prima di procedere.
- Controlla modello, versione completa e funzionamento del touchscreen. Conserva sul PC i backup verificati della stessa scheda, delle impostazioni, dei file personali, delle calibrazioni e del Canvas. Assicurati di avere una procedura di recupero per la tua scheda.
- Se hai modificato il Canvas, ripristina e verifica prima il firmware originale in **CC2 Control → Impostazioni → Integrazioni → Firmware Canvas**. Completa i riavvii richiesti e il ripristino dei file di avvio, se proposto. Disattivare RFID da solo lascia installata la modifica. Se il Canvas è già originale, lascialo invariato. In caso di errore, isolamento, verifica dubbia o operazione pendente, fermati e conserva registro e backup.

### Aggiornamento completo dal display

1. Scarica il file esatto dalla release **CC2L Clean SSH C2.1** e confronta dimensione e SHA-256 con i valori sopra. La parola `REVIEW` fa parte del nome verificato. Se il file manca o i dati differiscono, fermati.
2. Copia il solo file integro nella directory principale di una chiavetta FAT32. Mantieni nome ed estensione `.zip.sig`. Verifica anche la copia. Non estrarre il pacchetto.
3. A macchina fredda e inattiva, con obiettivi di riscaldamento a zero e nessuna operazione pendente, scegli **Offline Update** dal touchscreen. È un aggiornamento completo che può riscrivere componenti di avvio e cambiare slot. Escludi Panel Update e FEL. Se il file manca o viene rifiutato, fermati.
4. Conferma una sola volta e lascia alimentazione e chiavetta collegate fino al termine dell’aggiornamento e del riavvio. Se l’esito è incerto evita ulteriori tentativi, conserva il messaggio e chiedi assistenza.

### Dopo il riavvio

Controlla Home, touchscreen, temperature, rete, Canvas se presente e calibrazioni prima di stampare. Verifica gli offset e ripeti le calibrazioni mancanti. L’indirizzo IP può cambiare. Nella #522 sono cambiate anche le chiavi host SSH. In caso di avviso fermati e verifica l’identità della stampante e l’impronta tramite un canale indipendente e fidato prima di accettare una nuova chiave.

Il tester ha confermato il funzionamento della telecamera nell’app ELEGOO. La richiesta diretta sulla porta 8080 non ha restituito dati. Il mantenimento delle calibrazioni resta da confermare.

## English

**For the Centauri Carbon 2 L with the original ST7102 display only.** The classic CC2 uses a different file. Both non-Carbon models are excluded. Choose Clean to return to the ELEGOO interface and services while keeping SSH. Choose the Community Combo to use CC2 Control.

This custom Community image keeps SSH enabled. CC2 Control on port 8081 and Community networking extensions will be unavailable after installation. Settings and other user data may remain on the printer. Restrict SSH to a trusted local network.

### Before you choose

- In [#522](https://github.com/Neme77/centauri-carbon-2-community/issues/522#issuecomment-8101839265), **wannabe1st** installed this Clean image from Community R4.24 L7 with original Canvas firmware and then [returned to Community R4.26 L9](https://github.com/Neme77/centauri-carbon-2-community/issues/522#issuecomment-8102308748). That trial did not cover Stable 1.2.46 directly to Clean. Ask for confirmation before proceeding from a different or unknown base.
- Confirm your model, full firmware version and working touchscreen. Keep verified backups from this board, settings, personal files, calibrations and Canvas on your PC. Make sure you have a recovery path for your board.
- If you modified Canvas, restore and verify the original firmware first in **CC2 Control → Settings → Integrations → Canvas firmware**. Complete the requested restarts and the startup file restore if offered. Disabling RFID alone leaves the modification installed. Leave an original Canvas unchanged. Stop and keep the journal and backups if recovery is pending, the channel is isolated, verification is uncertain or an error appears.

### Full update from the touchscreen

1. Download the exact file from the **CC2L Clean SSH C2.1** release. Match its size and SHA-256 to the values above. Keep `REVIEW` in the verified filename. Stop if the file is missing or either value differs.
2. Put only the intact file in the root of a FAT32 USB drive. Keep the name and `.zip.sig` extension. Verify the USB copy too. Leave the package unopened.
3. With the printer cold and idle, heater targets at zero and no pending operations, select **Offline Update** on the touchscreen. This full update can rewrite boot components and switch slots. Do not use Panel Update or FEL. Stop if the file is missing or rejected.
4. Confirm once. Keep power and the USB drive connected through the update and reboot. If the result is uncertain, keep the message and ask for help before any further attempt.

### After restart

Check the home screen, touch response, temperatures, network, Canvas if fitted and calibrations before printing. Verify offsets and repeat missing calibrations. The IP address may change. The SSH host keys changed in #522. If you see a warning, stop and verify the printer identity and fingerprint through a separate trusted channel before accepting a new key.

The tester confirmed the camera worked in the ELEGOO app. A direct request on port 8080 returned no data. Calibration retention remains unconfirmed.

## SHA-256 · PowerShell

Nella cartella del file / In the download folder

```powershell
Get-FileHash -Algorithm SHA256 -LiteralPath '.\cc2l_eeb001_02.02.00.03_CLEAN_SSH_C2_1_REVIEW.zip.sig'
```
