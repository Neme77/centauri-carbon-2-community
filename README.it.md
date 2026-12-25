# Centauri Carbon 2 Community Firmware

[Home e download](README.md#downloads) · [Guida italiana al Combo](docs/INSTALL_COMBO.md#italiano) · [Novità e contributi](README.md#whats-new-in-community-45)

Usa lo stesso Combo per CC2 classica e CC2L con display ST7102. La CC2L mantiene il display originale ELEGOO. Il kit semioriginale è riservato alla classica. Sono escluse le Centauri 2 e 2 L non Carbon.

## Panel Update 1.2.40

**Solo per Community 4.5 RC R4.26 con CC2 Control 1.2.37 originale.** Scarica il file del tuo modello. Il Combo, il display, il firmware del Canvas e le calibrazioni rimangono invariati.

| **CC2** · Centauri Carbon 2 | **CC2L** · Centauri Carbon 2 L · ST7102 (L9) |
| :---: | :---: |
| <a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.40-R4.26/CC2_Control_1.2.40_R426_Auto_Panel_Update.cc2update"><img src="docs/images/downloads/panel-cc2.svg" alt="Download CC2 Panel Update 1.2.40" width="340"></a> | <a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.40-R4.26/CC2L_Control_1.2.40_R426_Auto_Panel_Update.cc2update"><img src="docs/images/downloads/panel-cc2l.svg" alt="Download CC2L Panel Update 1.2.40" width="340"></a> |
| [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.40-R4.26/CC2_Control_1.2.40_R426_Auto_Panel_Update.cc2update.sha256.txt) | [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.40-R4.26/CC2L_Control_1.2.40_R426_Auto_Panel_Update.cc2update.sha256.txt) |

### Primo aggiornamento manuale

1. Salva i backup sul PC. Attendi che la stampante sia fredda e inattiva, con riscaldamento spento e coda vuota. Metti in pausa la diretta e mantieni stabile l’alimentazione.
2. Controlla nome del file e SHA-256. Nel browser apri **CC2 Control → Impostazioni → Aggiornamenti**, verifica che la versione installata sia **1.2.37** e inserisci il codice LAN.
3. Apri la sezione per caricare un pacchetto firmato dal computer, scegli il file `.cc2update` e conferma la verifica locale. La verifica da sola non installa nulla.
4. Solo se il pacchetto risulta verificato e la versione selezionata è **1.2.40**, conferma una volta l’installazione. Attendi il riavvio di Control, aggiorna la pagina e controlla modello e versione. Se lo slicer mostra la vecchia pagina, apri una nuova finestra privata del browser.

In caso di errore fermati e conserva il messaggio. Chi usa una versione privata 1.2.38, 1.2.39 o 1.2.40, compresa FULL539, deve attendere un aggiornamento dedicato.

### Novità

La 1.2.37 richiede la scelta manuale del modello. Dalla 1.2.40 la campanella segnala i futuri aggiornamenti compatibili con la macchina. Download e installazione richiedono conferma.

Arrivano anche la correzione RFID per il registro in fase 9, il salvataggio dei temi suggeriti, la calibrazione facoltativa prima di ogni stampa e gli aggiornamenti delle traduzioni. La calibrazione usa la mesh adattiva quando il G-code lo consente. Negli altri casi sostituisce la mesh salvata per quel lato con una griglia completa 11 × 11.

Il menu dei piatti separa il ripristino della libreria con backup dall’azzeramento selettivo delle calibrazioni native. Dopo un azzeramento ripeti le calibrazioni interessate prima di stampare.

[Guida italiana](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.40-R4.26/Panel-1.2.40-IT.md) · [Novità e ringraziamenti](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/CC2-Control-1.2.40-R4.26) · [Impronte SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Control-1.2.40-R4.26/SHA256SUMS.txt)

## Ritorno all’interfaccia ELEGOO · Solo CC2 classica

**Se hai modificato il Canvas, ripristina e verifica prima il firmware originale del Canvas da CC2 Control.** Disattivare RFID non basta. Se lo stato è incerto, fermati e conserva registro e backup.

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Clean-C2.1-SSH/CC2_02_02_00_03_CLEAN_SSH_C2_1_REVIEW.zip.sig"><img src="docs/images/downloads/clean.svg" alt="Scarica Clean C2.1 con SSH per la sola CC2 classica" width="340"></a>

[Clean C2.1 e istruzioni](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/CC2-Clean-C2.1-SSH) · [Guida IT/EN](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Clean-C2.1-SSH/CC2-Clean-C2.1-IT-EN.txt) · [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Clean-C2.1-SSH/CC2_02_02_00_03_CLEAN_SSH_C2_1_REVIEW.zip.sig.sha256.txt)

Questa versione preliminare personalizzata per la base 02.02.00.03 ripristina interfaccia e servizi ELEGOO tramite **Offline Update**. SSH rimane attivo e CC2 Control non sarà più disponibile. I dati utente possono rimanere in memoria. Sono escluse CC2L e Centauri 2 e 2 L non Carbon.
