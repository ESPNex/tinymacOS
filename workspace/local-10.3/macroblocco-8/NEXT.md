> **Checkpoint corrente M8.3b.7:** [driver, Apple, contenitori, NTFS e regressione](M83B7-DRIVER-APPLE-NTFS-REGRESSIONE.md). Build `7fd2e6d8…`; 108 controlli integrati e 8/8 guest USB correnti PASS; Nuova matrice unica host 52/52 PASS, sorgenti invariati; namespace/grafica/mount e installazione-Recovery 512/4Kn PASS; altri 8/8 guest USB NTFS/exFAT/TMCFS2-512/4Kn PASS. Recovery senza installazione, trasferimenti Finder, catalogo 43 snapshot e backup Recovery 4Kn PASS. Export exFAT guest timeout 240 s e gate guest chooser/paginazione esteso aperti; nessun test lasciato in corso. APFS checkpoint tree, HFS directory hardlink, LZBITMAP e bootstrap/liste resident NTFS ora implementati: le precedenti voci «mancanti» sono storiche. Restano altre varianti, performance e accettazione fisica; nessuna chiusura M8 né release/commit/bump. Prove: `evidence-m83b7-current/manifest.json`.

> **Aggiornamento corrente — M8.3b.6 USB:** implementati esecutore unico e rimozione dello Spin esterno sulle attese BOT; build completa e 8 prove QEMU PASS sulla stessa nuova ISO, preservando i pin HID/input. [Rapporto USB](M83B6-USB-EXECUTOR-INTEGRATO.md). Le voci più sotto che dicono «Spin USB ancora da implementare» descrivono il checkpoint precedente; resta aperta l’accettazione su hardware fisico e la matrice M8 completa, non l’esistenza dell’intervento software.

> **Checkpoint corrente successivo — ABI namespace estesa.** Vedi **[M83B5-NAMESPACE-ABI-INTEGRATO.md](M83B5-NAMESPACE-ABI-INTEGRATO.md)** e `evidence-m83-namespace/manifest.json`. Le sezioni precedenti restano storiche: `PATHLEN=144` / `Dirent.name[48]` non descrivono più l’ABI corrente. La nuova ABI è 2048/1021 byte; i formati nativi persistenti rimangono 48 byte e richiedono valutazione separata. Nessuna chiusura globale M8.3b/M8.4.

# M8 — ordine aggiornato dalla richiesta dell’utente

## Priorità eseguite prima del resto

- [x] Revert dell’ottimizzazione palette-only nel loop desktop: percorso originale accento + sfondo + transizione. Il mapping kernel tema→sfondo non era stato rimosso ed è rimasto invariato.
- [x] Libreria app: niente velo scuro sul desktop, niente ombra propria catturata dal materiale; nuova variante frosted senza spesso bordo rifrangente/aloni interni.
- [x] Calcolatrice: eliminata soltanto la seconda lente full-bleed del tastierino, causa del bordo interno in basso a destra. Cronologia e cornice esterna non modificate.
- [x] Mission Control: oscuramento finale anche sulla barra dei menu, stessa fase dello sfondo e una sola applicazione; ripristino all’uscita verificato.
- [x] Build e prove reali nella VM, screenshot caricati e hash/size verificati su Drive: https://drive.google.com/drive/folders/13rcn8izgQOjVSbgxALro1ftP9oqwmj3R

## Prosecuzione già eseguita dopo gli screenshot

- [x] Backend mount/unmount per TMCFS2/FAT32/exFAT/NTFS: stato effettivo, flush prima di chiudere, file aperti→rifiuto, volume di avvio protetto, rollback su errore, nessun force-unmount, stato offline conservato nei rescan.
- [x] Comandi nativi `mount`, `umount`, `diskutil mount`, `diskutil unmount`.
- [x] Clic destro Monta/Smonta nel Finder; in Utility Disco pulsante nella toolbar accanto a S.O.S., con query di stato al disegno e al clic e ricontrollo nel kernel.
- [x] Host normali + ASan/UBSan sui quattro filesystem reali; guest retail su partizione FAT32/NVMe disposable: Terminale, menu Finder e toolbar Utility Disco, assenza azioni mount nel menu Utility, rimontaggio/readback, SHA-256 dell’intero disco invariata.
- [x] Al checkpoint grafico/mount precedente, tutti i 473 file baseline erano byte-identici. Dopo l’estensione bulk: 466 identici e 7 integrazioni storage esplicite, handler input/HID invariati; ricevuta `usb8-input-preservation.json`. Guard pre-authentication invariato.

## Ancora da completare — M8 NON concluso

1. Storage USB canonico **implementato e verificato parzialmente**: bulk negli adapter originali EHCI/xHCI/bridge, BOT/SCSI, block layer e bootstrap, flush/errori/timeout/reset, geometrie e hotplug. Due guest QEMU USB FAT32 xHCI/EHCI PASS: write/readback, smonta/rimonta, stesso-port detach/reattach su nuovo slot, tastiera/cursore e verifica mtools. Host O1/O2 ASan/UBSan e regressioni quattro filesystem PASS. **Ancora da fare prima di chiudere USB**: guest USB TMCFS2/exFAT/NTFS, 4Kn, Recovery/installato, stress input durante I/O sostenuto e guasti/disconnessione durante write. Nessun handler input/HID modificato; audit bulk esplicito senza refresh degli hash M0 originali. Vedere `USB8-STORAGE.md` e limiti single-LUN/BOT/8 slot non riutilizzati. Nessuna certificazione hardware USB3.1.
2. `hdiutil` nativo RAW/IMG/ISO/DMG: attach/detach/backend effettivo, parsing con bounds, scope varianti DMG esplicito. BaseSystem è già UDIF vero e viene verificato con decoder indipendente, non è una funzionalità hdiutil completata.
3. Accettazione integrata completa, Recovery/live/installato e regressioni; rimisurare le prestazioni sul prodotto finale, senza riutilizzare i vecchi numeri come benchmark della build corrente.
4. Solo dopo i gate: versione 10.3, commit/push, backup indipendente e release GitHub con ISO/checksum; video nuovo su Drive, soltanto M8.

## Ultima richiesta eseguita

- [x] Commit di sicurezza `80537612eeea68bda1efe8cc4b643d0cbc9c3937` pushato e SHA remoto verificato, prima di altre modifiche.
- [x] Backup Git storico + incremento M8 + metadati boundary/sorgenti originali su Drive; size/MD5 confrontati, ripristino indipendente e fsck PASS. Bundle locali rimossi dopo verifica; repository di lavoro conservato. La storia rimane shallow al confine documentato, non si inventano antenati assenti.
- [x] Mission Control: riferimento visivo macOS Sonoma esaminato; Dock visibile e luminoso mantenuto intenzionalmente, nessun velo globale sopra le miniature. Nuova prova pixel: nuclei opachi Dock invariati al 100%, barra oscurata al 100% del blend atteso.
- [x] Tre screenshot nuovi su Drive, stessa cartella delle priorità; size e MD5 verificati.

## Correzione successiva da screenshot utente

- [x] Eliminato il replay rettangolare di vecchio sfondo attorno al Dock, causa della fascia chiara sul Calendario.
- [x] Mission Control: vetro e sheet interni campionano la scena alla destinazione attuale, anche durante entrata/uscita, non le vecchie posizioni. Rimossa la cache AN_MC congelata; contenuto nativo conservato.
- [x] Normale + ASan/UBSan sul compositore/materiali reali; guest con tre finestre: spostare il Finder nativo non altera più le ottiche delle altre miniature (100% invarianti); regione Calendario/Dock stabile (100%). Nuovo PNG originale su Drive verificato.

Rapporto corrente: `USB8-STORAGE.md`; ottica pubblicata precedente: `MISSION-CONTROL-OTTICA.md`. Nessuna attività prosegue automaticamente dopo la fine di un checkpoint. Nessun tag/release/version bump/video M8 finale; M8 resta aperto.


## Nuove richieste utente — pianificate, implementazione non avviata

- [ ] Drag & drop: miniatura/icona effettiva di cartella o file al posto del quadrato generico.
- [ ] Dispositivo USB e volumi nella sidebar Finder, sincronizzati con hotplug ed espulsione.
- [ ] Menu contestuale Finder **Espelli**: vera espulsione device-wide, distinta da Smonta, con controllo volumi occupati/protetti e flush; errori espliciti, nessun cambiamento HID/input.
- [ ] Prima di iniziare queste aggiunte, rispondere sullo stato immagini disco: attach/mount RAW/IMG/ISO/DMG generico e navigazione contenuti **non disponibili attualmente**. Il vero BaseSystem UDIF per il boot non è un hdiutil funzionante.

Stato di questa richiesta: aggiornato soltanto il piano; nessuna nuova modifica al codice o build. In attesa del seguito dell’utente dopo il chiarimento preventivo.


## Priorità aggiornata — sospendere nuovi test immagini

Prima dei nuovi test: backend file-backed a 64 bit per RAW/IMG/ISO9660/DMG >128 MB, rimozione del cap provvisorio 64 MiB e supporto DMG compressi. Chiarire separatamente codec/contenitori, filesystem Apple e cifratura/password. Implementazione attuale non ancora conforme; non dichiarare supporto universale o M8 concluso. Vedere ultima sezione di `PIANO.md`.


## Perimetro immagini confermato — scelta apple_fs

L’utente ha scelto anche **HFS, HFS+ e APFS in sola lettura**, oltre ai contenitori RAW/IMG/ISO9660/DMG compressi e >128 MB. Cifratura/password escluse. Nuovi test sospesi fino all’implementazione dell’estensione. Il precedente backend snapshot da 64 MiB non è accettabile: sostituzione con lettura posizionale, cache limitata, pinning della sorgente e protezione dalle mutazioni. Distinguere riconoscimento della firma, decodifica del contenitore e reale navigazione dei file. Nessuna dichiarazione di supporto universale, release o pubblicazione anticipata.


## Checkpoint successivo — estensione scritta, non ancora accettata

Vedere `IMMAGINI-ESTENSIONE.md` per stato corrente e limiti effettivi. Il vecchio snapshot da 64 MiB è stato sostituito nel codice con file backing nativo/bootfs a 64 bit, cache limitate e pin sorgente; aggiunti multi-blkx, ADC/zlib/bzip2/LZFSE/XZ-LZMA2, HFS/HFS+/HFSX, APFS v2 RO iniziale e Apple Partition Map RO. Compilate soltanto 12 unità e dipendenze decode-only (log esterno `compile-only.log`), senza diagnostiche: **nessun nuovo test, sanitizer, guest, link/build ISO, commit o push**. Non supporto universale: restano sorgenti esterne, APFS sealed/compressione file/Unicode completo, varianti UDIF non XML/segmenti e limiti decoder da completare/valutare prima dei test. I PASS storici non verificano questo codice. Main e ISO pubblicati invariati. Input/HID non modificato.


## Checkpoint corrente — rimozione limiti una per una

Fa fede la checklist aggiornata `IMMAGINI-ESTENSIONE.md`, non le descrizioni storiche sopra. Codice: registri immagini/block estensibili, mappe DMG radix senza tetti run/XML, indirizzamento immagini u64 separato dai dischi scrivibili, sorgenti esterne/snapshot/annidate con pin/freeze e stack dedicati, allocazioni grandi da pagine fisiche, crescita LZFSE/dizionario XZ non cappati provvisoriamente, plist binario/resource fork UDIF, resource fork HFS e bootstrap overflow esteso, nomi reali APFS con alias stabili, FAT12/16 e runlist NTFS senza 64-run cap. Compilazione/link incrementale riusciti: **non accettazione**. Restano checksum/segmenti/NDIF, funzioni Apple avanzate/compressione/Unicode/namespace, attribute list/compressione NTFS, reattività, thumbnail contenuto e matrice finale. Nessun nuovo test/guest/commit/push o ISO. Non avviare il test finale dichiarando risolte le voci ancora aperte.


## Nuova richiesta: commit sicurezza, poi completamento e test finale M8

Commit WIP `558d813d4481449344a5d5c84b71212b35605f8a` creato e pushato; main remoto verificato (ricevuta `safety-558d813.json`). Successivamente implementati symlink HFS/APFS, hardlink file HFS, carrier decmpfs comuni, xattr/resource fork, confronti Unicode versionati, pruning APFS e miniatura drag del contenuto BMP/QOI/testo/cartelle con fallback icona. Compilazione/link incrementali riusciti; harness dei componenti scritto e compilato ma non eseguito. Le nuove modifiche non sono ancora committate. Le voci residue e la checklist aggiornata sono in `IMMAGINI-ESTENSIONE.md`: test finale M8 non avviato né superato, nessuna release/ISO. Non confondere la vecchia ISO con questa implementazione.


## Ultimo checkpoint — implementazione e verifiche parziali, M8 aperto

Implementati CRC32 UDIF data-fork/blkx/master e `hdiutil verify`, LZVN inline a finestre, miniature con UTF-8 rigoroso e parsing CLI diskN senza cap a 7. Test di componente immagini/Apple/miniature/ID con sanitizer PASS; regressioni host ForeignFs RW PASS; test ISO/BaseSystem e M0 PASS. Build completa pulita di app, kernel, Recovery, EFI e ISO locale riuscita con warning, **nessuna prova guest finale o release**. Gli artefatti restano in scratch esterno, non nel workspace persistente. Prove e hash salvati in `evidence-checksum-lzvn/`.

Fa fede l’ultima sezione di `IMMAGINI-ESTENSIONE.md` per implementazioni, limiti e test residui. Non tutti i limiti sono rimossi: M8 non concluso. Nessun nuovo commit/push/version bump/pubblicazione; git metadata esterno precedente assente nell’ambiente corrente. Hash storici M0 e pin input/HID non aggiornati.


## Esecuzione per sotto-macroblocchi — priorità percorso principale

L’utente ha chiesto più velocità e completamento per sotto-macroblocchi, scegliendo prima RAW/ISO/UDIF comuni, HFS+/APFS ordinari e reattività. Piano/stato operativo: **`SOTTOMACROBLOCCHI.md`**. Non serve chiedere nuovamente quale priorità seguire.

- M8.1: 36 casi manager/ImageSource/reader integrati PASS e prova live retail ISO + DMG zlib PASS, inclusi sorgente esterna, pin, verify/detach/corruzione; hash del disco sorgente invariato.
- M8.2a: 16 casi O1/O2 ASan/UBSan dei filesystem PASS e attach/lettura/detach HFS+/APFS live PASS su fixture strutturali. Non immagini certificate fsck/macOS; corpus reale da ampliare.
- M8.3a: corretta la ripetizione delle letture FAT con cache opt-in da 8 KiB a due vie e cursore con rilevatore di cicli, soltanto sulle sorgenti già pinnate/frozen. Fixture: callback 5.000→3, non benchmark di latenza. Il precedente timeout live è superato dalla nuova build. Regressioni RW e M0 ripetuti PASS.
- M8.3b (reattività complessiva, decode ripetuto/fs_gate), varianti avanzate e M8.4 restano aperti. **Nessuna chiusura completa M8, release, commit/push o video finale.**

Prove correnti persistenti: `evidence-subblocks/manifest.json`, log e screenshot accanto. ISO di prova esterna `m81-pinned-build`, SHA-256 `eba5a5481d8f8b5457784b8564dc5b0c835331636ebe44b8cd88f503360e3102`; non persistita nel workspace. Codice input/HID e hash M0 originali invariati. Git metadata storico esterno ancora assente.


### Richiesta corrente — M8.3b ampliato

Per indicazione esplicita dell’utente, M8.3b comprende anche **funzioni Apple avanzate, segmenti/NDIF, namespace/NTFS e latenza delle decodifiche**, oltre a reattività/lifetime già pianificate. Vedere M8.3b.1–5 in `SOTTOMACROBLOCCHI.md`. Nessuna voce è rimossa dal perimetro né dichiarata risolta dal riordino. Implementazione corrente: riduzione delle decodifiche ripetute dei codec comuni, con validazione e sorgente immutabile preservate.


## Checkpoint precedente — M8.3b.1, decodifiche comuni verificate

**Implementati** cursore incrementale ADC/zlib/bzip2/XZ e tre finestre LRU da 64 KiB nel manager, soltanto su backing immutabile/pinnato. Validazione integrale prima della prima finestra preservata; rewind e cambio run non nascondono limiti/costi. Il tentativo a due finestre ha fallito il caso integrato di attraversamento dati/metadati: corretto a tre, con diagnostica fallita conservata.

**Nuovi gate sulla nuova build:** 10 casi cursore O1/O2 ASan+UBSan PASS, 44 casi manager/reader PASS (inclusi quattro file da 4 MiB letti in 1.024 richieste ciascuno), build completa PASS con warning, 32 comandi live PASS, M0 PASS con hash storici e pin input invariati. Live: ISO/zlib, HFS+/APFS strutturali, SHA-256 esatto del file da 4 MiB in DMG ADC/zlib/bzip2/XZ, detach finale e hash completo backing FAT32/NVMe invariato. Campioni CPU host e tempi guest registrati, non certificazione input/IRQ-off.

ISO attuale provata: `25877eded929d8b27cb940e51627f67e9f45e49ade8ebd010dabfc922e98f37c`, scratch esterno `/var/tmp/tmc-m83b/build/tinymacOS-10.2.6-x86_64.iso`. **Non sostituire la provenienza delle prove precedenti:** quelle con SHA `eba5a548…` restano storiche.

Rapporto: **`M83B-DECODIFICHE.md`**. Nuove prove persistenti: **`evidence-m83b-1/manifest.json`** e log/ricevute/screenshot adiacenti; gli oggetti e l’ISO non sono nel backup persistente.

**M8.3b.1 ancora parziale:** LZFSE stateless, validazione iniziale sincrona/revalidazione al cambio run, seek casuali e corpus/performance più ampi. **M8.3b.2–5 e M8.4 aperti**, senza rimuovere funzioni Apple avanzate, segmenti/NDIF o namespace/NTFS. Nessun input/HID modificato, commit/push, bump, release, upload o video finale. Prossimo lavoro operativo: completare le residue decodifiche e affrontare reattività/lifetime, quindi Apple/segmenti/namespace nell’ordine concordato.


## Checkpoint precedente — LZFSE incrementale e lifetime reale

**Superato il residuo LZFSE stateless del checkpoint precedente:** `ImageSource`/manager usano ora il cursore incrementale anche per LZFSE, conservando validazione integrale, history limitata e cleanup. Nessun decoder upstream/input/HID/lock/scheduler modificato.

Gate aggiornati: **18 casi cursore O1/O2 ASan+UBSan PASS**, inclusi LZFSE FSE/LZVN/raw e **129 MiB LZFSE/zlib**; **46 casi manager PASS**; **2 modalità del nuovo gate lifetime PASS** con backend TMCFS2, snapshot e collector reali; build completa PASS con warning; **45 comandi live PASS** sulla nuova ISO. Provata nel guest anche la catena DMG zlib → DMG LZFSE, hash del file, rollback del figlio corrotto, rifiuto detach/umount del padre occupato, detach in ordine e inventario vuoto. Hash backing FAT32/NVMe invariato. M0 PASS: hash storici e pin input invariati.

Nuova ISO esterna provata: `040a34f4027099896270609fb89cc937357cb1a659fc8ffd1e72568c881e645a`, in `/var/tmp/tmc-m83b-next/build/`. Rapporto corrente **`M83B-LZFSE-LIFETIME.md`**; 19 file di prova e fingerprint persistenti in **`evidence-m83b-lzfse-lifetime/manifest.json`**. Le prove precedenti con SHA `25877ede…`/`eba5a548…` restano storiche. La dipendenza encoder `lzfse==0.4.2` è soltanto dei test, fissata con hash in `tests/requirements-image-stream.txt` e installata fuori workspace.

**Non chiusi M8.3b/M8.** Restano costo iniziale/seek/revalidazione e corpus più ampio in .1; fs_gate/IRQ-off, ownership/preemption e concorrenza in .2; funzioni Apple avanzate, segmenti/NDIF e namespace/NTFS in .3–5; matrice finale M8.4. Il gate lifetime conferma protezioni esistenti, non implementa né certifica un nuovo lock preemptible. Prossimo nodo operativo: reattività sicura sotto fs_gate, senza modifiche HID/input o abilitazione ingenua degli IRQ; poi funzioni avanzate nell’ordine concordato. Nessun commit/push, bump, release, upload o video finale.


## Checkpoint precedente — M8.3b.2, pacchetto gate/preemption/lifetime

Su richiesta dell’utente, eseguito un **pacchetto di sotto-macroblocco**, non un singolo fix: gate filesystem task-owned ricorsivo/FIFO, attesa schedulabile, autorizzazione IRQ-on con guardia dei lock CPU-owned, riferimenti holder/waiter e pin fino al rilascio uaccess, terminazione differita senza ritorno user, conservazione del claim dello stack e ordine FS→cfg→disco corretto. Input/HID e relativo blocco PIT invariati; M0 con hash/pin originali PASS.

Gate: implementazione reale del lock con 8 thread / 24.000 grant e 48.000 acquisizioni per modalità normale/sanitizzata, terminate/reap/pin-continuazione PASS; 46 casi manager, 2 modalità lifetime FS2, regressioni M3/VM/FS2/NVMe/UI PASS. Build completa PASS con warning. **Live UP (1 vCPU) PASS**: input visibile mentre verify/attach oltre 128 MiB possiedono il gate (campioni 0,307/0,393 s), Ctrl-C con continuazione protetta, secondo Terminale in contesa, hash esatto del file da 129 MiB, detach/inventario vuoto e backing invariato. **45 comandi live SMP sulla stessa ISO finale PASS**, inclusi cinque codec e immagini annidate.

Rapporto corrente **`M83B2-GATE-PREEMPTION.md`**. Prove persistenti: **`evidence-m83b2-gate/manifest.json`** e 31 file adiacenti, con log/ricevute/screenshot/patch e fingerprint. ISO esterna verificata **`d1bb59278a3c216d598ffe9d90e8ef997f02d5b23e67138dce10aad976f43a2b`**, `/var/tmp/tmc-m83b2/final-build/tinymacOS-10.2.6-x86_64.iso`. Le prove delle build precedenti restano storiche, non sono state sovrascritte.

**M8.3b.2 ancora parziale:** gli Spin/polling fisici disco/controller/USB restano IRQ-off; fault/timeout, concorrenza/sessione/cancellazione e corpus più ampi richiedono ulteriori gate. Namespace globale ancora serializzato: una richiesta filesystem sincrona della UI può attendere. Ctrl-C mantiene vivo il kernel fino al rilascio, non promette aborto immediato/rollback di ogni operazione. La prova live UP non equivale alla matrice hardware.

**M8.3b.1 e .3–5 restano aperti** per costi iniziali/seek/corpus, funzioni Apple avanzate, segmenti/NDIF e namespace/NTFS; invariato M8.4 Recovery/installato/USB/4Kn/fault/input/performance/grafica. Nessuna voce eliminata o spostata per dichiarare M8 concluso. Nessun commit/push, bump, release, upload o video finale. Workspace circa 99 MB, inferiore a 128 MB.


## Checkpoint corrente — blocco integrato M8.3b.2–5 (ancora parziale)

Richiesta mantenuta **in un solo pacchetto**: driver fisici/fault, Apple, segmenti/NDIF e namespace/NTFS. Rapporto corrente **`M83-INTEGRATO-DRIVER-APPLE-CONTENITORI-NTFS.md`**; ricevute in **`evidence-m83-unified/manifest.json`**. Non tutte le varianti richieste sono completate.

- [x] AHCI/NVMe sotto gate task-owned anche per read/flush, yield nativo autorizzato, cfg senza Spin lungo; deadline AHCI 1/30 s e buffer DMA distinti per ogni porta tentata, anche IDENTIFY falliti.
- [x] Due guest **UP** sulla ISO finale: timeout nativo da circa 31 s con backend QEMU ancora limitato, Spotlight visibile durante possesso gate (NVMe 0,309 s; AHCI 0,365 s), errore senza pubblicazione, Terminale utilizzabile dopo unthrottle e backing invariato. Non prova hardware reale/IRQ massimo.
- [x] FastUnicodeCompare HFS con tabella TN1150 pinned, ignorabili e ordine normalizzazione→folding; prove di provenienza numerica e runtime. Non significa Apple avanzato interamente risolto.
- [x] Set UDIF con data fork concatenati, stream compresso attraverso le parti, UUID/ordine/bounds/CRC/pin/cleanup; naming comune e legacy, descrittore in una parte. NDIF MacBinary II/III zero/stored/ADC realmente decodificati e letti. Non tutte le varianti segmentate/NDIF.
- [x] Reader privato NTFS con scratch dinamico per record >4 KiB, DATA ATTRIBUTE_LIST e LZNT1/sparse/initialized length; fixture da 8 KiB e resident da 6.000 byte, corruzione/OOM/I/O/cleanup PASS. Nomi privati da 1.021 byte, prova lossless oltre 100 byte. Non migrazione ABI globale né corpus universale NTFS.
- [x] Host: 56 casi manager in due modalità più 42 fault segmenti, lifetime FS2, Apple, NTFS, driver/gate, CRC, ForeignFs RW/export+fsck, cache, M3, FS2, UI e USB BOT/bulk PASS. M0 563 hash + 5 estensioni esplicite/input pins invariati PASS; 183 file / 2.680 letterali.
- [x] **66 comandi live SMP** e nuova regressione **UP 129 MiB/contesa/Ctrl-C** sulla stessa ISO finale dei fault PASS; inventari vuoti e hash backing invariati. Le prove della prima ISO intermedia sono separate, non usate per certificare quella finale.

ISO finale del checkpoint, solo scratch esterno: **`8b7817334850f1ffb8d3313a8eb200ac4f732242a3c20106c3c92508c1ebef7d`**, `/var/tmp/tmc-m83-unified/final-build/tinymacOS-10.2.6-x86_64.iso`. Build completa app/kernel/Recovery/EFI PASS con warning, non accettazione finale M8.

**Restano bloccanti e nello stesso perimetro richiesto:** USB IRQ-off/core/HCD/lifetime/fault/hot-unplug e concorrenza/sessione estese; APFS sealed/Fusion/checkpoint-tree/snapshot/firmlink; HFS journal sporco/directory hardlink/alias e LZBITMAP; varianti segmenti/NDIF e corpus reali; `PATHLEN=144`/`Dirent.name[48]` end-to-end e bootstrap/liste NTFS residui; decode iniziale/seek/revalidazione/performance; matrice M8.4 live/Recovery/installato/USB/4Kn/input/fault/grafica. Nessuna voce rimossa, nessun supporto universale dichiarato.

HID/input non modificati, baseline storiche non aggiornate. Nessun nuovo commit/push, bump, release, upload, video o Vercel. Sorgenti/log/fixture compattate e schermate persistiti; ISO/oggetti/media grandi fuori workspace. Workspace circa 114 MB, sotto 128 MB.

## Prosecuzione verificata: namespace condiviso e nuova regressione integrata

- [x] ABI kernel/app ricompilata insieme: percorsi 2048 byte e nomi Dirent 1021 byte; normalizzatori, Finder/pannelli, clipboard/Terminale, FD/sorgenti immagini e adapter FAT32/exFAT/NTFS aggiornati. Non compatibilità garantita con vecchi eseguibili né allargamento dei formati nativi persistenti.
- [x] Copia utenti iterativa/paginata, cancellazione nativa DFS heap, frame ricorsivi foreign/cross-volume su heap, grandi liste fuori stack; Process temporaneo kext heap-owned e letture corte/OOM pulite. Audit frame kext da 96384 a 1104 byte; non prova del massimo call-chain/IRQ.
- [x] Nomi volume APFS reali lunghi, alias stabili mantenuti; fixture UTF-8 da 240 byte. Non sealed/Fusion/snapshot/firmlink.
- [x] Host normali + ASan/UBSan: namespace FAT32/NTFS/exFAT da 1708 byte + fsck; FS2 200 livelli, trasferimenti 1100 file/24 livelli/32 fault write e cold remount; pannelli/paginazione/clipboard, Apple, NTFS avanzato, segmenti/NDIF/codec/lifetime e driver/BOT. Un’aspettativa stale del test sidebar è stata riprodotta sul Finder pre-edit e corretta soltanto nella fixture, poi suite completa PASS.
- [x] Nuova build PASS; **8 comandi guest UP per percorsi lunghi**, **66 comandi SMP contenitori/Apple/codec**, **12 controlli UP 129 MiB/contesa/Ctrl-C**, nuovi timeout **NVMe e AHCI UP**, tutti sulla ISO `dbbbe7c14c947428932756c719fffd88de5419752aea792477e38140eaf9078e` e backing invariati. Primo tentativo SMP interrotto conservato separatamente, mai contato PASS.
- [x] M0: 563 hash bloccati + 5 estensioni bulk storiche esplicite, input/HID e baseline non modificati. Inventario corrente 183 file / 2681 letterali. 62 sorgenti fingerprint/archiviati e patch da 18 genitori pre-edit ricostruita byte-identica; soltanto 2 genitori anche verificabili nel manifest precedente.
- [ ] USB fisico IRQ-off/core/HCD/hot-unplug/fault/late DMA; Apple avanzato e LZBITMAP; ulteriori segmenti/NDIF e corpus; bootstrap MFT/liste/stream NTFS residui e matrice sorgenti immagini NTFS; compatibilità upgrade ABI/limiti nomi nativi; decode/seek/revalidazione/performance; matrice M8.4 completa. Restano nello stesso perimetro richiesto, non sono stati eliminati né dichiarati supportati per solo rifiuto.

Report e ricevute: `M83B5-NAMESPACE-ABI-INTEGRATO.md`, `evidence-m83-namespace/manifest.json`. Nessuna release/bump/commit/push/upload/video/Vercel nuovo; media grandi fuori workspace. La ISO in scratch non è un backup indipendente.
