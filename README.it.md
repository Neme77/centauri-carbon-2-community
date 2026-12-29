# Centauri Carbon 2 Community Firmware

[Home e download](README.md#downloads) · [Guida italiana al Combo](docs/INSTALL_COMBO.md#italiano) · [Novità e contributi](README.md#whats-new-in-community-45)

Usa lo stesso Combo per CC2 classica e CC2L con display ST7102. La CC2L mantiene il display originale ELEGOO. Il kit semioriginale è riservato alla classica. Sono escluse le Centauri 2 e 2 L non Carbon.

## Community 4.5 Stable Edition · CC2 Control 1.2.46

La Stable Edition include Control 1.2.46 e SSH sulla base ELEGOO 02.02.00.03. Apri [Releases](https://github.com/Neme77/centauri-carbon-2-community/releases) e scegli il nome esatto riportato nella [guida con le impronte SHA-256](docs/INSTALL_COMBO.md#italiano). Se manca il pacchetto, attendi la pubblicazione.

**Hai già la Community 4.5 RC R4.26?** Su entrambi i modelli puoi installare direttamente il Combo Stable. Non servono la Clean o un aggiornamento intermedio del pannello. Fai prima il backup. Sulla classica con il kit semioriginale, ripristina la grafica Community prima di aggiornare. Completa eventuali operazioni Canvas in sospeso.

| Pacchetto | Quando usarlo |
| --- | --- |
| [Combo per CC2 e CC2L](docs/INSTALL_COMBO.md#preparazione-e-aggiornamento) | Copia il file `.combo.zip.sig` integro sulla chiavetta FAT32. Dal display scegli **Offline Update**. Control è già incluso. |
| [Display semioriginale](docs/INSTALL_COMBO.md#display-semioriginale) | Solo per la classica, dopo aver verificato il Combo. Serve l’installatore abbinato. Conserva cartella e ricevuta. |
| [CC2 Assist 7.5.0](docs/INSTALL_COMBO.md#aggiornamenti-del-pannello-e-assist) | Per Windows x64. Controlla separatamente firmware e pannello. Salva gli archivi e verifica le esclusioni prima di confermare la pulizia. |

Ripristina l’eventuale grafica semioriginale con la cartella e la ricevuta del kit precedente prima dell’aggiornamento. Conserva i backup. Se un’operazione Canvas è sospesa o ha esito incerto, fermati e conserva il registro.

### Novità

- La campanella segnala gli aggiornamenti di Control compatibili con il modello e la base installata. Scegli tu quando scaricarli e installarli.
- **OctoEverywhere** ora apre CC2 Control con **Connect**. Aggiorna il plugin di OctoEverywhere, imposta `frontend_port = 8081` nella sezione `[relay]` di `octoeverywhere.conf` e riavvia il plugin. Vale per il pannello HTTP predefinito. Con la password HTTPS attiva serve una configurazione separata e compatibile del Companion. [Guida ufficiale](https://help.octoeverywhere.com/knowledge-base/elegoo/elegoo-centauri-carbon-2-cc2-control-frontend-port)
- **Home Assistant · MQTT Discovery** rileva quattro sensori in sola lettura per stato della stampante, avanzamento della stampa, temperatura dell’ugello e del piatto. Usa il [broker MQTT già configurato in Home Assistant](https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery) con Discovery attivo e prefisso predefinito. In **Impostazioni → Integrazioni → Home Assistant** configura il collegamento e conferma con il codice LAN. La funzione è disattivata di default e non accetta comandi da MQTT.
- **Password del pannello** facoltativa via HTTPS. Configura prima il certificato. La password è indipendente da SSH.
- **Ricorda il codice LAN** salva il codice nel browser dopo la verifica della stampante. Se hai attivato la protezione del pannello, accedi prima di salvare il codice.
- Il Combo corregge l’errore 408 di ElegooSlicer in modalità LAN Only ([#544](https://github.com/Neme77/centauri-carbon-2-community/issues/544)) e riconosce i registri RFID compatibili durante il passaggio alla Stable.
- Grazie ad AJIADb9 per la compressione della [pagina iniziale](https://github.com/Neme77/centauri-carbon-2-community/pull/543) e delle [traduzioni](https://github.com/Neme77/centauri-carbon-2-community/pull/547), per le attese ridotte durante i nuovi tentativi di movimento e per la gestione dello stato di stampa dopo la perdita di una risposta MQTT ([#548](https://github.com/Neme77/centauri-carbon-2-community/pull/548)).
- Il menu dei piatti offre una conferma separata e un backup prima di correggere i permessi riconosciuti del file nativo. Ripeti le calibrazioni azzerate prima di stampare.

Control 1.2.46 verifica anche i profili RFID storici dopo una migrazione. Se il ripristino resta in fase 9, conserva il registro e il backup .44. Archivia il marcatore solo quando Control verifica la migrazione e chiede conferma.

Restano disponibili il salvataggio dei temi suggeriti, la calibrazione facoltativa prima di ogni stampa e gli aggiornamenti delle traduzioni. La calibrazione usa la mesh adattiva quando il G-code lo consente. Negli altri casi sostituisce la mesh salvata per quel lato con una griglia completa 11 × 11.

**Prove del Combo completo 1.2.46.** Neme77 ha confermato il funzionamento sulla classica, RFID compreso. wannabe1st ha confermato la prova sulla CC2L ST7102.

### Contributi e prove

Abbiamo integrato anche singole modifiche da PR non unite per intero.

- **Jiří ([HeiderakCZ](https://github.com/HeiderakCZ))** ha contribuito alla calibrazione prima della stampa con la [#534](https://github.com/Neme77/centauri-carbon-2-community/pull/534) e al salvataggio dei temi suggeriti con la [#535](https://github.com/Neme77/centauri-carbon-2-community/pull/535). I file compatibili usano la mesh adattiva. Negli altri casi una griglia 11 × 11 sostituisce la mesh salvata per quel lato. Restano escluse le modifiche alla cover e alla ventola.
- **[AJIADb9](https://github.com/AJIADb9)** ha contribuito alla compressione della pagina iniziale con la [#543](https://github.com/Neme77/centauri-carbon-2-community/pull/543), alle traduzioni compresse con la [#547](https://github.com/Neme77/centauri-carbon-2-community/pull/547) e alle migliorie su movimenti e stato della stampa con la [#548](https://github.com/Neme77/centauri-carbon-2-community/pull/548). Le successive modifiche alla frequenza di lettura RFID restano escluse.
- **[pezso92](https://github.com/pezso92)** ha migliorato l’ungherese nella [#532](https://github.com/Neme77/centauri-carbon-2-community/pull/532). **Neme77** ha integrato backup dei piatti e azzeramenti selettivi con [#537](https://github.com/Neme77/centauri-carbon-2-community/pull/537) e [#538](https://github.com/Neme77/centauri-carbon-2-community/pull/538), aggiornamenti del pannello per modello con [#540](https://github.com/Neme77/centauri-carbon-2-community/pull/540) e pacchetti Stable con [#552](https://github.com/Neme77/centauri-carbon-2-community/pull/552).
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

<a href="docs/INSTALL_CLEAN_CC2L.md#italiano"><img src="docs/images/downloads/clean-cc2l.svg" alt="Guida CC2L Clean SSH C2.1 · ST7102" width="340"></a>

Per la **Centauri Carbon 2 L con display ST7102**. Usa solo il file dedicato alla L. Controlla prima la versione di partenza e lo stato del Canvas. Se manca questa voce su Releases, attendi la pubblicazione.

`cc2l_eeb001_02.02.00.03_CLEAN_SSH_C2_1_REVIEW.zip.sig`

[Guida e impronta](docs/INSTALL_CLEAN_CC2L.md#italiano) · [Releases](https://github.com/Neme77/centauri-carbon-2-community/releases)

</td>
</tr>
</table>
