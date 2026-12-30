# Centauri Carbon 2 Community Firmware

[Home e download](README.md#downloads) · [Guida italiana al Combo](docs/INSTALL_COMBO.md#italiano) · [Novità](#novità) · [Contributi e prove](#contributi-e-prove)

Usa lo stesso Combo per CC2 classica e CC2L con display ST7102. La CC2L mantiene il display originale ELEGOO. Il kit semioriginale è riservato alla classica. Sono escluse le Centauri 2 e 2 L non Carbon.

## Community 4.5 Stable Edition Revision 2 · CC2 Control 1.2.47

La Stable Edition Revision 2 include Control 1.2.47 e SSH sulla base ELEGOO 02.02.00.03. Verifica file e impronte con la [guida al Combo](docs/INSTALL_COMBO.md#italiano).

**Hai già la Community 4.5 RC R4.26 o la Stable 1.2.45 / 1.2.46?** Su entrambi i modelli puoi installare direttamente il Combo Stable. Non servono la Clean o un aggiornamento intermedio del pannello. Fai prima il backup. Sulla classica con il kit semioriginale, ripristina la grafica Community prima di aggiornare. Completa eventuali operazioni Canvas in sospeso.

| Pacchetto | Quando usarlo |
| --- | --- |
| [Combo per CC2 e CC2L](https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-Stable-Rev2-1.2.47/cc2_02.02.00.03_Community_4_5_Stable_Edition_Rev2_1_2_47.combo.zip.sig) · [Guida](docs/INSTALL_COMBO.md#preparazione-e-aggiornamento) · [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-Stable-Rev2-1.2.47/cc2_02.02.00.03_Community_4_5_Stable_Edition_Rev2_1_2_47.combo.zip.sig.sha256.txt) | Copia il file `.combo.zip.sig` integro sulla chiavetta FAT32. Dal display scegli **Offline Update**. Control è già incluso. Anche se hai il pannello di prova 1.2.47, per la correzione di ElegooSlicer serve il Combo completo. [Note di rilascio](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/V4.5-Stable-Rev2-1.2.47) |
| [Display semioriginale](https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-Stable-Rev2-1.2.47/CC2-SemiOriginal-Display-4.5-Stable-Rev2-1.2.47.zip) · [Guida](docs/INSTALL_COMBO.md#display-semioriginale) · [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-Stable-Rev2-1.2.47/CC2-SemiOriginal-Display-4.5-Stable-Rev2-1.2.47.zip.sha256.txt) | Solo per la classica, dopo aver verificato il Combo. Serve l’installatore abbinato. Conserva cartella e ricevuta. |
| [CC2 Assist 7.5.0 Rev2](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Assist-7.5.0-Rev2/CC2-Assist-V7.5.0-Rev2-1.2.47-Windows-x64.zip) · [Guida](docs/INSTALL_COMBO.md#aggiornamenti-del-pannello-e-assist) · [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Assist-7.5.0-Rev2/CC2-Assist-V7.5.0-Rev2-1.2.47-Windows-x64.zip.sha256.txt) | Per Windows x64. Controlla separatamente firmware e pannello. Salva gli archivi e verifica le esclusioni prima di confermare la pulizia. |

Se usi la grafica semioriginale, torna allo stile Community con la cartella e la ricevuta del kit precedente prima di aggiornare il firmware. Conserva i backup. Se un’operazione Canvas è sospesa o ha esito incerto, fermati e conserva il registro.

[Sorgenti di Control](https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-Stable-Rev2-1.2.47/CC2-Control-1.2.47-Rev2-source.zip) · [Builder](https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-Stable-Rev2-1.2.47/CC2-Community-4.5-Stable-Rev2-1.2.47-builder.zip) · [Guida IT/EN](https://github.com/Neme77/centauri-carbon-2-community/releases/download/V4.5-Stable-Rev2-1.2.47/CC2-Combo-Stable-Rev2-1.2.47-IT-EN.txt)

### Novità

#### Revision 2 · Control 1.2.47

- **ElegooSlicer con account ELEGOO attivo.** Puoi inviare una stampa tramite IP locale e codice LAN anche con LAN Only disattivata. La correzione richiede il Combo completo.
- **Calibrazioni** riunisce Input Shaper, PID di ugello e piatto, cella di carico e distanza di rotazione. Puoi fare la Home direttamente dalla scheda Input Shaper e poi confermare la calibrazione. Grazie a Jiří Heider ([HeiderakCZ](https://github.com/HeiderakCZ)) per la [#549](https://github.com/Neme77/centauri-carbon-2-community/pull/549).
- **Luce automatica della camera.** Puoi scegliere l’accensione a inizio stampa, due lampeggi e lo spegnimento a fine stampa riuscita, oltre al timer di inattività. A stampante inattiva, ogni riaccensione manuale fa ripartire il timer da zero. Grazie a k69sknk e Neme77 per [#556](https://github.com/Neme77/centauri-carbon-2-community/issues/556) e [#560](https://github.com/Neme77/centauri-carbon-2-community/pull/560).
- **Traduzioni ungheresi.** Grazie a pezso92 per i messaggi più chiari su sicurezza, riscaldamento e calibrazione nella #559.
- **Nomi host attendibili.** In **Impostazioni → Connessioni** puoi autorizzare fino a otto nomi. DNS, nome visualizzato e certificato HTTPS si configurano separatamente. Grazie a drhead e Neme77 per [#555](https://github.com/Neme77/centauri-carbon-2-community/issues/555) e [#558](https://github.com/Neme77/centauri-carbon-2-community/pull/558).
- **Stato RFID.** Il pannello evita di ricalcolare l’impronta dell’app a ogni lettura se il programma è invariato. La verifica resta completa prima delle operazioni RFID. Grazie ad AJIADb9 per la [#548](https://github.com/Neme77/centauri-carbon-2-community/pull/548).

#### Già nella Stable 1.2.46

- La campanella segnala gli aggiornamenti di Control compatibili con il modello e la base installata. Scegli tu quando scaricarli e installarli.
- **OctoEverywhere** ora apre CC2 Control con **Connect**. Aggiorna il plugin di OctoEverywhere, imposta `frontend_port = 8081` nella sezione `[relay]` di `octoeverywhere.conf` e riavvia il plugin. Vale per il pannello HTTP predefinito. Con la password HTTPS attiva serve una configurazione separata e compatibile del Companion. [Guida ufficiale](https://help.octoeverywhere.com/knowledge-base/elegoo/elegoo-centauri-carbon-2-cc2-control-frontend-port)
- **Home Assistant · MQTT Discovery** rileva quattro sensori in sola lettura per stato della stampante, avanzamento della stampa, temperatura dell’ugello e del piatto. Usa il [broker MQTT già configurato in Home Assistant](https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery) con Discovery attivo e prefisso predefinito. In **Impostazioni → Integrazioni → Home Assistant** configura il collegamento e conferma con il codice LAN. La funzione è disattivata di default e non accetta comandi da MQTT.
- **Password del pannello** facoltativa via HTTPS. Configura prima il certificato. La password è indipendente da SSH.
- **Ricorda il codice LAN** salva il codice nel browser dopo la verifica della stampante. Se hai attivato la protezione del pannello, accedi prima di salvare il codice.
- Il Combo corregge l’errore 408 di ElegooSlicer in modalità LAN Only ([#544](https://github.com/Neme77/centauri-carbon-2-community/issues/544)) e riconosce i registri RFID compatibili durante il passaggio alla Stable.
- Grazie ad AJIADb9 per la compressione della [pagina iniziale](https://github.com/Neme77/centauri-carbon-2-community/pull/543) e delle [traduzioni](https://github.com/Neme77/centauri-carbon-2-community/pull/547), per le attese ridotte durante i nuovi tentativi di movimento e per la gestione dello stato di stampa dopo la perdita di una risposta MQTT ([#548](https://github.com/Neme77/centauri-carbon-2-community/pull/548)).
- Il menu dei piatti offre una conferma separata e un backup prima di correggere i permessi riconosciuti del file nativo. Ripeti le calibrazioni azzerate prima di stampare.

Control 1.2.46 verifica anche i profili RFID storici dopo una migrazione. Se il ripristino resta in fase 9, conserva il registro e il backup .44. Archivia il marcatore solo quando Control verifica la migrazione e chiede conferma.

Puoi salvare i temi suggeriti, scegliere la calibrazione prima di ogni stampa e fare il backup della libreria dei piatti separatamente dalle calibrazioni native. La traduzione ungherese e le etichette in russo sono state aggiornate.

**Prima build della Revision 2.** Neme77 ha verificato avvio, RFID e invio da ElegooSlicer con IP e codice LAN ad account ELEGOO attivo sulla CC2 classica. Grazie a wannabe1st per la conferma di avvio sulla CC2L ST7102. Neme77 ha poi verificato il timer corretto sulla CC2 con il pannello manuale e aggiornato il firmatario dei cataloghi nella [#551](https://github.com/Neme77/centauri-carbon-2-community/pull/551) e integrato i pacchetti della Revision 2 nella [#563](https://github.com/Neme77/centauri-carbon-2-community/pull/563).

**Prove del Combo completo 1.2.46.** Neme77 ha confermato il funzionamento sulla classica, RFID compreso. wannabe1st ha confermato la prova sulla CC2L ST7102.

### Contributi e prove

Abbiamo integrato anche singole modifiche da PR non unite per intero.

- **Jiří ([HeiderakCZ](https://github.com/HeiderakCZ))** ha contribuito alla calibrazione prima della stampa con la [#534](https://github.com/Neme77/centauri-carbon-2-community/pull/534) e al salvataggio dei temi suggeriti con la [#535](https://github.com/Neme77/centauri-carbon-2-community/pull/535). I file compatibili usano la mesh adattiva. Negli altri casi una griglia 11 × 11 sostituisce la mesh salvata per quel lato. Restano escluse le modifiche alla cover e alla ventola.
- **[AJIADb9](https://github.com/AJIADb9)** ha contribuito alla compressione della pagina iniziale con la [#543](https://github.com/Neme77/centauri-carbon-2-community/pull/543), alle traduzioni compresse con la [#547](https://github.com/Neme77/centauri-carbon-2-community/pull/547) e alle migliorie su movimenti e stato della stampa con la [#548](https://github.com/Neme77/centauri-carbon-2-community/pull/548). La Revision 2 include anche la lettura ottimizzata dello stato RFID.
- **[pezso92](https://github.com/pezso92)** ha migliorato l’ungherese nella [#532](https://github.com/Neme77/centauri-carbon-2-community/pull/532). **Neme77** ha integrato backup dei piatti e azzeramenti selettivi con [#537](https://github.com/Neme77/centauri-carbon-2-community/pull/537) e [#538](https://github.com/Neme77/centauri-carbon-2-community/pull/538), aggiornamenti del pannello per modello con [#540](https://github.com/Neme77/centauri-carbon-2-community/pull/540) e pacchetti Stable con [#552](https://github.com/Neme77/centauri-carbon-2-community/pull/552).
- Le guide al primo aggiornamento del pannello sono state pubblicate nelle [#541](https://github.com/Neme77/centauri-carbon-2-community/pull/541) e [#542](https://github.com/Neme77/centauri-carbon-2-community/pull/542) da **Neme77**.
- Grazie a **Quinn Damerell e al team OctoEverywhere** per il [supporto a CC2 Control](https://github.com/QuinnDamerell/OctoPrint-OctoEverywhere/commit/6eccbc4285505d6eaa5ba95109c1861bce745603), ad **awpjnederpelt-hash** per la [#544](https://github.com/Neme77/centauri-carbon-2-community/issues/544), a **ken4157** per la [#539](https://github.com/Neme77/centauri-carbon-2-community/issues/539), a **wannabe1st** e **csomortamas1980-eng** per la [#522](https://github.com/Neme77/centauri-carbon-2-community/issues/522).
- Grazie anche a **Jiří, Barry, DamiBFryta, RoisinDubh79** e a tutti i beta tester delle diverse versioni Community. [Altri contributi](https://github.com/Neme77/centauri-carbon-2-community/blob/main/docs/CONTRIBUTORS.md)

## Ritorno all’interfaccia ELEGOO

Scegli una sola **Clean SSH C2.1** per il tuo modello. Entrambe sono immagini Community per la base 02.02.00.03. Ripristinano l’interfaccia e i servizi ELEGOO mantenendo SSH. CC2 Control non sarà più disponibile. I dati utente possono rimanere in memoria.

**Prima di installare la Clean, ripristina e verifica il firmware originale del Canvas se lo hai modificato.** Disattivare RFID da solo lascia installato il firmware modificato. Se lo stato è incerto, fermati e conserva registro e backup.

<table>
<tr>
<td width="50%" valign="top">

#### CC2 classica

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Clean-C2.1-SSH/CC2_02_02_00_03_CLEAN_SSH_C2_1_REVIEW.zip.sig"><img src="docs/images/downloads/clean.svg" alt="Scarica Clean C2.1 con SSH per la sola CC2 classica" width="340"></a>

[Clean C2.1 e istruzioni](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/CC2-Clean-C2.1-SSH) · [Guida IT/EN](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Clean-C2.1-SSH/CC2-Clean-C2.1-IT-EN.txt) · [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2-Clean-C2.1-SSH/CC2_02_02_00_03_CLEAN_SSH_C2_1_REVIEW.zip.sig.sha256.txt)

Solo **CC2 classica**. Se usi il display semioriginale, torna prima allo stile Community con il kit e la ricevuta originali.

</td>
<td width="50%" valign="top">

#### CC2L · ST7102

<a href="https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2L-Clean-C2.1-SSH/cc2l_eeb001_02.02.00.03_CLEAN_SSH_C2_1_REVIEW.zip.sig"><img src="docs/images/downloads/clean-cc2l.svg" alt="Scarica CC2L Clean SSH C2.1 · ST7102" width="340"></a>

Per la **Centauri Carbon 2 L con display ST7102**. Usa solo il file dedicato alla L. La [prova della Clean](https://github.com/Neme77/centauri-carbon-2-community/releases/tag/CC2L-Clean-C2.1-SSH) è partita dalla R4.24 L7 con Canvas originale. Se parti da una base diversa, incluse entrambe le edizioni Stable, chiedi conferma prima di usare la Clean.

`cc2l_eeb001_02.02.00.03_CLEAN_SSH_C2_1_REVIEW.zip.sig`

[Guida IT/EN](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2L-Clean-C2.1-SSH/CC2L-Clean-C2.1-IT-EN.txt) · [SHA-256](https://github.com/Neme77/centauri-carbon-2-community/releases/download/CC2L-Clean-C2.1-SSH/cc2l_eeb001_02.02.00.03_CLEAN_SSH_C2_1_REVIEW.zip.sig.sha256.txt)

</td>
</tr>
</table>
