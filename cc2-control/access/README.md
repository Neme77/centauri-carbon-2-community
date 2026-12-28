# CC2 Control 1.2.44 · accesso al pannello

Versione di sviluppo comune a CC2 e CC2L su Stable B. Non installare il binario di laboratorio. Nessun aggiornamento firmato è incluso. Le istruzioni descrivono il flusso previsto per il collaudo dopo il confezionamento di due Panel Update distinti.

## Cosa cambia

- In assenza della cartella privata, la porta HTTP 8081 funziona come nella 1.2.43. La porta 8443 resta chiusa. Nessun utente o password predefinita.
- Con certificato e configurazione esplicita di prima installazione è disponibile anche HTTPS sulla 8443. La password resta spenta fino alla conferma.
- In **Impostazioni → Connessioni → Password del pannello e disconnessione** si apre la pagina `/access`. Per l'attivazione servono un collegamento HTTPS attendibile, il codice LAN e due inserimenti della nuova password. Usare almeno 15 caratteri e non oltre 256 byte. La pagina iniziale di accesso supporta italiano e inglese secondo il browser.
- A protezione attiva la 8081 mostra soltanto l'indicazione per HTTPS ai browser che aprono la pagina iniziale e rifiuta l'accesso di rete alle API. Le richieste interne autorizzate passano dai controlli originali. Nessuna autorizzazione si basa su intestazioni proxy.
- Il pannello richiede il login anche via HTTPS. La password non sostituisce le conferme LAN. Per cambiare o disattivare la password servono sessione valida, password corrente e codice LAN. Cambiare password chiude le altre sessioni. Disattivarla riapre l'accesso HTTP dalla LAN. **Esci** invalida soltanto la sessione corrente.
- Le sessioni restano in memoria, al massimo otto. Scadono dopo 30 minuti senza richieste o 12 ore complessive e al riavvio del processo. Il polling del pannello conta come attività. Dopo cinque errori il login attende 60 secondi. Il limite è condiviso tra i client.
- Password e cookie non viaggiano nella query. Il programma salva solo sale casuale e risultato di PBKDF2-HMAC-SHA256 con 600.000 iterazioni. Usa cookie `__Host-cc2access` con `Secure`, `HttpOnly` e `SameSite=Strict`. Il calcolo viene eseguito da un solo worker alla volta. Riferimenti tecnici nelle guide OWASP su [password](https://cheatsheetseries.owasp.org/cheatsheets/Password_Storage_Cheat_Sheet.html) e [sessioni](https://cheatsheetseries.owasp.org/cheatsheets/Session_Management_Cheat_Sheet.html).

## Preparazione riservata al proprietario

Il certificato richiede un passaggio esterno al pannello. Predisporre una chiave PEM individuale non cifrata per il servizio, una catena PEM e la CA pubblica di fiducia. Usare un certificato server valido per gli indirizzi o nomi realmente utilizzati, compreso l'IP visto da Companion. Per un cambio LAN/Wi-Fi coprire entrambi gli indirizzi prima della commutazione. Preferire indirizzi riservati. Non ignorare avvisi del browser. Conservare la chiave privata della CA fuori dalla stampante.

Su un PC protetto, in una cartella privata non sincronizzata, il seguente esempio usa solo dati locali. Gli indirizzi di documentazione vanno sostituiti.

```text
python -I -B access/prepare.py --host 192.0.2.10 --host 192.0.2.11 --cert fullchain.pem --key key.pem --ca ca.pem --target nuova-configurazione
```

La prova locale controlla nomi, date, fiducia e coppia chiave-certificato senza rete. Imposta lo stato iniziale spento e rifiuta di sovrascrivere una cartella esistente. Su Windows proteggere anche le autorizzazioni della cartella. Il risultato contiene una chiave privata. Non allegarlo alle segnalazioni e non inserirlo nel firmware o nei backup esportabili.

Al primo allestimento il proprietario dovrà trasferire la configurazione tramite canale amministrativo già verificato. Il percorso finale è `/opt/usr/cc2-panel-access`, cartella 0700 con `fullchain.pem`, `key.pem` e `state` 0600, proprietario del servizio. Predisporre tutti i file in luogo privato e pubblicare la cartella intera al termine. Non sostituire una configurazione attiva con quella iniziale. Il caricamento avviene all'avvio del processo. Non è previsto un servizio di rete aggiuntivo permanente. La porta deve essere raggiungibile dai soli client previsti.

Non distribuire nuove chiavi private per un semplice aggiornamento del pannello. Per il rinnovo conservare lo stato esistente. Se la configurazione di una protezione attiva è guasta, l'accesso di rete resta bloccato. Conservare l'intera cartella privata e utilizzare l'accesso amministrativo verificato per ripristinarla. In caso di password dimenticata, un reset dello stato da parte del proprietario comporta la riapertura HTTP e richiede una LAN isolata. La cancellazione dell'intera cartella o un downgrade a una versione precedente eliminano l'applicazione della protezione al successivo avvio. Non è disponibile un recupero anonimo via browser.

## Perimetro e limiti

Le integrazioni che chiamano direttamente le API Control sulla 8081, inclusi i client di terzi e il profilo Orca che punta al pannello, richiedono un percorso autenticato o la protezione disattivata. Il broker MQTT di Home Assistant in uscita continua a usare le sue credenziali. Il firmware ELEGOO, la camera nativa sulla 8080, SSH, i servizi nativi di file e WebSocket e Panda sulla 7125 restano separati. La password non protegge l'intera stampante. Non esporre queste porte a Internet.

Per l'accesso protetto da OctoEverywhere serve l'adattatore Companion separato. Non è stata apportata alcuna modifica al progetto pubblico. La convalida reale su browser, Companion, videocamera, display, cambio di IP e controllo della RAM durante una stampa richiede ancora una prova dedicata. L'uso di HTTPS può influire anche sulle pagine esterne che forniscono esclusivamente HTTP.
