# M8 — riparazione cache sorgente e nuova matrice

**Stato: riparazione verificata sulla nuova ISO; non accettazione finale M8.** La matrice host unica è 58/58 PASS. Tutti i rerun guest validi elencati sono conclusi; i tentativi con input errati rimangono fallimenti storici distinti.

## Difetto riprodotto e intervento

La fixture HFS `journal-partial-overlap.img`, attraverso il vero manager, ImageSource e reader HFS, richiedeva **141 accessi / 9.240.576 byte** al backing per stat, lettura completa in blocchi di 8 KiB ed EOF di un file da 70.123 byte. La cache raw aveva una sola finestra da 64 KiB; il reader alterna metadati/catalogo, dati, journal-info e journal. Riapertura e validazione del journal restano attive a ogni operazione: non sono stati eliminati controlli d'integrità per velocizzare il percorso.

`fs/images.c` ora conserva **quattro finestre da 64 KiB**, con sostituzione per recenza e pubblicazione della finestra solo dopo lettura completa riuscita. Cache limitata al lifetime già pinned/frozen della sorgente, rilascio integrale e gestione OOM. Costo aggiuntivo: **196.608 byte per attachment**, non proporzionale alla dimensione del file.

Con lo stesso workload host: **4 accessi / 262.144 byte**, contenuto completo ed EOF esatti. Nuova regressione `test-image8-raw-cache.sh`: **O1 e O2, UBSan sul vero trampoline di stack e ASan sullo stack host PASS**, compreso errore di riempimento e retry. Il runner canonico usa O1; il passaggio O2 e il suo adapter esatto sono conservati nelle evidenze. Gli oggetti codec upstream rimangono freestanding non strumentati come negli altri test manager. I contatori host non sono latenza guest o misura hardware.

La matrice host include ora la nuova suite: **58 suite**, non 57. Il test lifetime riceve il corpus manager completo con i due file AppleDouble, anziché la precedente directory incompleta. I vecchi fallimenti non vengono sovrascritti.

## Nuovo artefatto

Build completa app/kernel/Recovery/EFI riuscita: **53,779 s, 118 warning**; non è una build warning-free.

ISO sperimentale ancora 10.2.6, SHA256:

`66d2ecb42a3396c236c49f0cafb9e8a83d358b2223af8becf06bc40802334d5d`

Hash KernelCache, RecoveryKernel ed EFI in `evidence-m8-cache-repair/artifact.json`.

## Risultati già conclusi

| Esecuzione sulla nuova ISO | Esito | Durata |
|---|---|---:|
| HFS avanzato live | **30/30 PASS**, backing invariato | 241,547 s |
| HFS avanzato Recovery ottica | **30/30 PASS**, backing invariato | 230,754 s |
| Fusion live, positivi e negativi insieme | **19/19 PASS**, backing invariato | 151,428 s |
| Fusion Recovery ottica, positivi e negativi insieme | **19/19 PASS**, backing invariato | 142,512 s |
| Regressione host unica 58 suite | **58/58 PASS**, fingerprint sorgenti invariato | 2.596,764 s |
| AppCryptex macOS autentico live | **5/5 PASS**, backing invariato | 94,469 s |
| AppCryptex macOS autentico Recovery ottica | **5/5 PASS**, backing invariato | 64,160 s |
| APFS avanzato live, fixture rigenerate | **25/25 PASS**, backing invariato | 235,673 s |
| APFS avanzato Recovery ottica, fixture rigenerate | **25/25 PASS**, backing invariato | 204,919 s |
| DMG Apple SF-Mono/NY originali, host | **PASS**, confronto pkg indipendente nei due modi manager | 19,145 s |
| DMG Apple SF-Mono/NY originali, live | **17/17 PASS**, backing invariato, font non installati | 400,728 s |

Il comando HFS precedentemente scaduto al deadline invariato di 180 s conclude ora l'hash della stessa fixture in **1,400 s live / 0,895 s Recovery**. Sono singoli campioni end-to-end del driver guest, non una distribuzione prestazionale o certificazione hardware. Nessun timeout aumentato; nessuna modifica a HID/input/font/assets.

Un primo avvio dell'orchestratore aveva PATH incompleto (`mcopy` non trovato), prima dell'avvio delle VM. Tentativo fermato insieme alla regressione host appena avviata, fallimenti conservati in `harness-failure/`, ambiente corretto e sequenza riavviata da build. Non sono errori trasformati in PASS né prove guest eseguite.

La prima selezione APFS puntava inoltre a una directory di fixture vecchia: il branch sealed conteneva indirizzi figli assoluti 64/65, anziché relativi alla radice 57/58. Il reader l'ha rifiutata; i due tentativi live/Recovery rimangono **FAIL** e il primo orchestratore termina **exit 1**, non viene rinominato verde. La rigenerazione con il generatore sorgente corrente produce SHA `583ae89a…`, identico alla fixture della precedente prova APFS riuscita, diverso dallo stale `8a64d6f0…`. Le differenze on-disk e gli hash backing invariati sono registrati in `apfs-fixture-input-analysis.json`. Nessuna modifica di produzione o timeout per il rerun: solo input corrente rigenerato. Il runner riproducibile è stato corretto per rigenerare sempre prima dei guest APFS. Il supplemento corretto termina **exit 0**, con entrambe le prove APFS complete, corpus Apple host/live, O2 e M0 finale PASS; fingerprint sorgenti e hash dei quattro artefatti invariati. Questo non trasforma il precedente orchestratore exit 1 in una singola sequenza interamente verde.

## Verifiche aggiuntive e prestazioni

- **M0 finale PASS:** 562 pin byte-locked + 6 estensioni storage già revisionate; hash storici e pin delle funzioni input invariati. Nessuna modifica a HID, handler tastiera/mouse, font, asset o upload.
- Fingerprint sorgenti prima/dopo matrice e supplemento: **nessuna modifica**. ISO, KernelCache, RecoveryKernel ed EFI ricontrollati identici agli hash della build.
- **BaseSystem indipendente PASS:** estratto dalla ISO con xorriso, interpretato e convertito da QEMU come DMG da 8 MiB logici; raw decodificato identico al data fork; mtools legge RecoveryKernel e Recovery volume identici ai prodotti build; `fsck.fat -n` exit 0. Non sostituisce installazione/Recovery interna.
- AppCryptex: singolo hash guest ora **10,501 s live / 2,346 s Recovery**, rispetto al precedente campione live di 83,099 s. Non sono cinque ripetizioni o soglie p95 accettate.
- **Nessun miglioramento universale dichiarato:** il nuovo run completo SF-Mono/NY live dura 400,728 s, contro 283,451 s del precedente campione. Tutti i controlli passano, ma questo campione è più lento. La riduzione I/O HFS non certifica la performance di ogni decoder/CRC o la reattività UI; servono serie isolate ripetute, come richiesto dal piano.

## Evidenze e limiti

Runner riproducibile: `m8-repair-runner.py`; raccolta compatta: `m8-repair-collect.py`. Media e log completi restano esterni al workspace; JSON e log compressi, senza immagini né payload Apple, in `evidence-m8-cache-repair/`.

Questa riparazione non sostituisce il piano vincolante dei 61 gate: installato/Recovery interna, altre combinazioni trasporto/settore, UI/lock/trasferimenti, varianti e corpus ancora mancanti, trust chain/policy Apple e prestazioni complete restano da accettare. Nessuna release 10.3, video finale o certificazione fisica viene dedotta da questi risultati.
