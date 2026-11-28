# M8.3b.6 — USB: Spin esterno rimosso con esecutore unico BOT/core/HCD

**Stato: intervento software USB implementato, compilato e verificato con host model e otto prove guest sulla stessa nuova ISO. Non è la chiusura dell’intero M8 né una certificazione su hardware fisico.**

Questo checkpoint aggiorna la precedente voce «Spin esterno USB e coordinamento BOT/core/HCD da implementare». Non la nasconde come semplice limitazione documentale: il percorso di produzione è cambiato. I vecchi rapporti restano evidenza storica delle rispettive build.

## Cosa è cambiato realmente

- Nuovi `include/usb_executor.h` e `storage/usb_executor.c`: passaggio esplicito dal boot monothread al worker USB esistente, pubblicato prima di `smp_start` e dell’esecuzione utente.
- `storage/blockdev.c`: lettura, scrittura, flush ed eject USB passano dal gate filesystem task-owned e dall’esecutore. Rimosso il `disk_lock` esterno che teneva gli IRQ disabilitati durante l’intera attesa BOT. Controllo dei pin sorgente e scrittura rimangono una singola transazione.
- Dopo il passaggio, **solo il worker** legge lo stato grezzo della classe ed esegue BOT/core/HCD; il poll hook verifica il proprietario. Poll, LED e operazioni storage sono coordinati dallo stesso worker, non da guardie globali usate concorrentemente da task diversi.
- Mailbox `EMPTY → QUEUED → RUNNING → DONE → EMPTY`, pubblicazione acquire/release e una sola richiesta ammessa dal `fs_gate`. Il worker non acquisisce quel gate, evitando il deadlock con il richiedente in attesa.
- Bounce kernel statico da **128 KiB**: il worker di proc[0] non dereferenzia indirizzi utente nel CR3 del richiedente. Nessuna copia parziale verso la destinazione su lettura fallita, nessun replay automatico delle scritture.
- Il richiedente attende con `fs_storage_poll`, IRQ abilitati, nessuno Spin e riferimenti/continuazione conservati anche dopo Ctrl-C. La mailbox non è riutilizzabile prima che il richiedente abbia osservato DONE.
- Metadati USB pubblicati dal worker con un piccolo Spin limitato alle copie, stringhe modello immutabili per slot e aggiornamento di offline/generazione prima del completamento.
- Contatori diagnostici di richieste, errori, attese, durata e intervalli IRQ-off delimitati dagli hook. **Non misurano tutti gli IRQ-off del kernel.**

Il contratto richiede un contesto runtime filesystem autorizzato e protetto da riferimenti; un nuovo chiamante kernel non autorizzato riceve errore, non un accesso grezzo concorrente. Non esiste una scorciatoia runtime che riattivi il fallback di boot.

**Capacità, senza equivoci:** l’adattatore contiene 64 snapshot, mentre la classe canonica corrente, lasciata byte-identica, riserva **8 slot monotoni**. Non è stato ampliato quel limite, né promesso hotplug illimitato. Le richieste del block ABI restano al massimo 256 settori da 512 byte.

## Preservazione input e lifetime

Non sono stati modificati gli handler HID/input, il blocco PIT/input, il codice vendor, i servizi canonici di progressione ricorsiva, i trasporti bulk o la classe BOT. Rimangono il drain delle URB, le callback/BH/work originali e i riferimenti differiti del disconnect.

Il controllo M0 mantiene **563 hash storici immutabili e le cinque eccezioni bulk preesistenti**; non sono state allargate le eccezioni né rigenerati i pin per consentire modifiche all’input. Ulteriori hash, presi dai parent pre-intervento, verificano callback tastiera/puntatore/registrazione e bootstrap canonico in `drivers/linux_usbcore.c`. L’inventario dei call site enumera anche il vecchio shim LED, invariato e privo di chiamanti di produzione: non è un secondo percorso runtime autorizzato.

## Build verificata

- Build completa live e Recovery: **exit 0, 118 warning**; non è una build senza warning.
- ISO esterna: `/var/tmp/tmc-usb-executor/final-build/tinymacOS-10.2.6-x86_64.iso`.
- SHA-256 ISO: `e0c5b2006b2e62d5b613582b1caaca937f8b6a253e1beb366a1756f94c22af53`.
- SHA-256 `kernel.debug`: `4f48342bc2127db5d900dd51e40aef83fce42330f808fea3027906cfa0fea16a`.
- Nessun incremento di versione pubblica, commit, push o pubblicazione della ISO. Gli artefatti voluminosi rimangono esterni; sorgenti ed evidenze ridotte sono persistenti.

La precedente ISO namespace `dbbbe7c…` e la prima build USB intermedia `500b3f62…` **non** sono la ISO finale di questa tabella.

## Gate host sui sorgenti correnti

| Gate | Esito e contenuto |
|---|---|
| Esecutore reale, O1/O2 ASan+UBSan | PASS: 6 client, 720 trasferimenti più flush, 10.000 osservazioni metadati, proprietario unico, IF attivo, bounce fino a 128 KiB, errore senza copia parziale, limiti, continuazione morente e disconnect; 1.445 richieste drenate, 50 errori deliberati per esecuzione |
| Classe BOT/SCSI reale, wire model | PASS O1/O2: capacità, 4Kn RMW, split, CSW, residue, STALL, sense, timeout/reset e nessun replay |
| HCD bulk originali, DMA non identity | PASS O1/O2 xHCI/EHCI: callback/requeue, cancel, timeout, teardown, failure budget e preservazione dello stato interrupt |
| Gate filesystem e terminate/reap reali | PASS normale/sanitizzato: contesa, migrazione, riferimenti, pulizia differita di processo/stack e politica di attesa |
| Driver AHCI/NVMe e fault | PASS nelle suite host complete rieseguite; non trasformati in nuove prove fisiche/native guest sulla ISO finale |
| Contratti sorgente e M0 | PASS: collegamento esecutore, pin input invariati, nessun nuovo call site grezzo nascosto e inventario UI aggiornato |

I doppi host sono dichiarati nei test: i test del mailbox non pretendono di emulare da soli il protocollo USB; classe e HCD hanno gate separati sulle rispettive implementazioni reali.

## Otto ricevute guest PASS, stessa ISO finale

Tutte usano QEMU TCG e dispositivi USB virtuali reali, tastiera USB senza PS/2 e osservazione QMP in sola lettura dei contatori. Nessuna iniezione di syscall, registri o memoria guest.

| Prova | xHCI | EHCI |
|---|---|---|
| FAT32: lettura/copia/scrittura, flush, unmount/remount, readback host indipendente, detach/reattach stesso porto e nuovo slot, cursore/tastiera | PASS; 136 inviate/136 completate, zero errori | PASS; 136/136, zero errori |
| Backend USB con una risposta NBD esterna ritardata di 6 s: timeout BOT, reset/cancel/drain, errore, nessuna immagine pubblicata e nessuna scrittura al backend | PASS; input visibile a 0,307 s, errore/drain a 7,315 s | PASS; input a 0,308 s, errore/drain a 7,356 s |
| UP, verifica lunga e Ctrl-C con richiesta USB ancora pendente, secondo Terminale concorrente, attach/hash/detach di ISO decodificata oltre 128 MiB | PASS; 1 kill differita, 948 attese gate, 1.463/1.463 richieste finali | PASS; 1 kill differita, 1.188 attese gate, 1.463/1.463 finali |
| Ctrl-C con mailbox attiva **e rimozione effettiva del device storage virtuale durante la richiesta**; teardown, generazione offline e continuazione drenata | PASS; 1 kill differita, generazione 2→3, 24/24 finali, errore atteso | PASS; 1 kill differita, generazione 2→3, 24/24 finali, errore atteso |

Nelle prove UP lunghe, input durante verifica/attach: xHCI **0,325/0,307 s**, EHCI **0,306/0,321 s**. In tutti gli otto esiti finali non sono state eseguite operazioni del worker con IF disabilitato/Spin attivo: contatore dei rifiuti **0**. I backing delle prove di sola lettura risultano identici prima/dopo; i casi FAT32 in scrittura sono verificati separatamente con mtools host.

Questi sono intervalli host shortcut/Enter→pixel con TCG, non deadline fisiche certificate. Il server NBD è un fixture host loopback, non un dispositivo USB fisico. In particolare QEMU può trattenere il proprio lock globale durante il drain della cancellazione: l’input iniziale sotto attesa è provato, **non** una latenza continua garantita durante tutto il drain dell’emulatore.

### IRQ-off residui: dati, non uno zero inventato

Nella prova FAT32 finale, massimi osservati dagli hook core/fisico: xHCI **0,254/2,974 ms**, EHCI **0,404/14,554 ms**. Sono intervalli sotto TCG, inclusivi delle pause host; non comprendono tutte le sezioni native Spin e non sono misure su scheda. La correzione elimina lo Spin esterno lungo sull’intera attesa BOT, **non** tutte le sezioni critiche IRQ-off necessarie a core/HCD.

## Tentativi falliti/interrotti conservati

1. Il primo fault con throttle QEMU a 1 byte/s ha mostrato input iniziale funzionante, poi QMP e uscita QEMU bloccati. Backtrace host: `bdrv_aio_cancel` nel thread vCPU e main loop in attesa del BQL. Non è contato PASS. Sostituito con un timer indipendente nel server NBD esterno, che permette al drain di terminare.
2. Una prova xHCI è stata uccisa dall’OOM del banco host durante un tentativo con troppi guest concorrenti; `dmesg` conserva PID e causa. Due altre catene sono state fermate prima di completare. Non sono ricevute PASS. La matrice conclusiva è stata eseguita sequenzialmente; le prove sostitutive hanno ricevute autonome.
3. La prima invocazione diretta di `./build.sh` non eseguibile è uscita 126; le build effettive sono eseguite con `bash build.sh` e sono uscite 0.

Non sono stati modificati codice guest o pin input per mascherare questi esiti.

## Evidenze e riproduzione

- `evidence-usb-executor/manifest.json`: identità ISO/kernel, **8 ricevute PASS**, **36 sorgenti**, parent e hash delle evidenze.
- `checkpoint-sources.tar.gz`, `source-sha256.json`: sorgenti del checkpoint, incluso codice USB non modificato rilevante.
- `before.tar.gz`, `before-sha256.json`, `production.patch`: quattro parent di produzione e il vecchio contratto statico, con diff delle quattro unità di produzione modificate. Non sono un backup indipendente dell’intero repository.
- Log build compresso, regressioni, M0, contratti, ricevute/screenshot e tentativi falliti/interrotti rimangono distinti.
- Contratto tecnico e comandi di prova: `tinymacOS/docs/usb-executor.md`.

## Cosa non dichiaro completato

Resta l’accettazione su **hardware USB fisico**: controller/media diversi, scollegamenti elettrici/cable loss, DMA tardivo reale, power management e stress IRQ-off misurato. Restano inoltre la matrice completa Recovery/installato/4Kn e gli altri perimetri M8 già aperti: Apple avanzato, ulteriori varianti contenitori/corpus, NTFS avanzato e prestazioni. La compilazione Recovery non equivale a un’esecuzione Recovery verificata.

Il `fs_gate` resta globale e serializza il namespace: una UI che richiede sincronicamente il filesystem può attendere. Ctrl-C mantiene viva la continuazione necessaria alla pulizia, non promette interruzione immediata o rollback universale delle scritture.

**Conclusione circoscritta:** non è più corretto dire che lo Spin esterno USB e il coordinamento software BOT/core/HCD siano soltanto da implementare. Sono implementati e verificati nei casi sopra; non è ancora corretto dire «TUTTO M8 completato» o «USB certificato su hardware». 
