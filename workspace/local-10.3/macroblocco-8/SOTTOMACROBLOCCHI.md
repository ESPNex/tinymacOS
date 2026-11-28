> **Checkpoint corrente M8.3b.7:** [driver, Apple, contenitori, NTFS e regressione](M83B7-DRIVER-APPLE-NTFS-REGRESSIONE.md). Build `7fd2e6d8…`; 108 controlli integrati e 8/8 guest USB correnti PASS; Nuova matrice unica host 52/52 PASS, sorgenti invariati; namespace/grafica/mount e installazione-Recovery 512/4Kn PASS; altri 8/8 guest USB NTFS/exFAT/TMCFS2-512/4Kn PASS. Recovery senza installazione, trasferimenti Finder, catalogo 43 snapshot e backup Recovery 4Kn PASS. Export exFAT guest timeout 240 s e gate guest chooser/paginazione esteso aperti; nessun test lasciato in corso. APFS checkpoint tree, HFS directory hardlink, LZBITMAP e bootstrap/liste resident NTFS ora implementati: le precedenti voci «mancanti» sono storiche. Restano altre varianti, performance e accettazione fisica; nessuna chiusura M8 né release/commit/bump. Prove: `evidence-m83b7-current/manifest.json`.

> **Aggiornamento corrente — M8.3b.6 USB:** implementati esecutore unico e rimozione dello Spin esterno sulle attese BOT; build completa e 8 prove QEMU PASS sulla stessa nuova ISO, preservando i pin HID/input. [Rapporto USB](M83B6-USB-EXECUTOR-INTEGRATO.md). Le voci più sotto che dicono «Spin USB ancora da implementare» descrivono il checkpoint precedente; resta aperta l’accettazione su hardware fisico e la matrice M8 completa, non l’esistenza dell’intervento software.

> **Checkpoint corrente successivo — ABI namespace estesa.** Vedi **[M83B5-NAMESPACE-ABI-INTEGRATO.md](M83B5-NAMESPACE-ABI-INTEGRATO.md)** e `evidence-m83-namespace/manifest.json`. Le sezioni precedenti restano storiche: `PATHLEN=144` / `Dirent.name[48]` non descrivono più l’ABI corrente. La nuova ABI è 2048/1021 byte; i formati nativi persistenti rimangono 48 byte e richiedono valutazione separata. Nessuna chiusura globale M8.3b/M8.4.

# M8 — esecuzione per sotto-macroblocchi

Priorità scelta dall’utente: **prima il percorso principale** RAW/ISO/UDIF comuni, HFS+/APFS ordinari e reattività. Le varianti avanzate restano requisiti aperti e impediscono di dichiarare M8 interamente completato. Nessuna ulteriore conferma necessaria per proseguire questo ordine.

## Quadro operativo

| Sotto-macroblocco | Risultato / stato | Gate residuo |
|---|---|---|
| **M8.1 — contenitori e ciclo immagini comune** | Gate host integrato superato; gate live ISO e DMG zlib superato | Estendere la matrice guest a tutti i codec/varianti e a Recovery/installato in M8.4; segmenti/NDIF rimangono fuori dal sotto-gate comune, non cancellati |
| **M8.2a — reader Apple ordinari su fixture strutturali** | 16 casi O1/O2 ASan/UBSan superati; attach tramite manager host e lettura HFS+/APFS nel guest live superati | Immagini da formatter/macOS indipendenti e corpus di compatibilità restano da ampliare |
| **M8.2b — varianti Apple avanzate** | Trasferito nel perimetro M8.3b per richiesta utente; requisiti ancora aperti | Vedere M8.3b.3 e M8.3b.5; nessuna funzionalità dichiarata implementata dal trasferimento |
| **M8.3a — costo del backing FAT immutabile** | Cache limitata e cursore di catena implementati; gate host superato e percorso live ISO/zlib sbloccato | Ulteriore stress di sorgenti annidate/snapshot e varianti FAT/exFAT |
| **M8.3b — completamento funzionale e reattività** | In lavorazione per sotto-voci | Latenza decodifiche, IRQ-off/fs_gate, funzioni Apple avanzate, segmenti/NDIF, namespace/NTFS, concorrenza e misure guest; nessuna modifica input/HID per mascherare problemi |
| **M8.4 — matrice integrata** | Non concluso | Live/Recovery/installato, USB TMCFS2/exFAT/NTFS/4Kn, fault/stress input, prestazioni e grafica; poi pubblicazione finale |

## M8.1 — prova reale del percorso principale

`tests/test-image8-manager.sh` esegue il **manager e ImageSource reali**, non soltanto il parser. I confini host di processo/lock/block registry e file I/O sono doppi dichiarati. 18 fixture in due modalità: UBSan con il vero trampoline `image_stack.S` e verifica dell’indirizzo dello stack di backing; ASan/UBSan con stack host per controllare ownership e rollback senza dichiarare supporto ASan del cambio stack.

Copertura: ISO raw, IMG sparse 129 MiB, UDIF raw/ADC/zlib/bzip2/LZFSE/XZ, XML e plist binario, molte mappe, checksum corrotti/sconosciuti, HFS+/HFSX/APFS ordinari e metadati Apple invalidi. Include verify separato, attach, navigazione, detach, ID >7, writer preesistente, pin, busy, fallimenti I/O/registry e ogni boundary di allocazione fino al successo, rilascio completo delle risorse. I codec upstream sono oggetti freestanding non sanitizzati.

`tests/image8_manager_guest.py` usa la build retail, tastiera virtuale reale e il Terminale senza servizi di test nel guest. Live con sorgente su partizione FAT32/NVMe disposable:

- attach ISO, lettura del contenuto noto, rifiuto di smontare la sorgente, detach;
- verify del file DMG zlib, attach, lettura del contenuto noto, verify del disco e detach;
- DMG corrotto rifiutato e `hdiutil info` senza immagini residue;
- SHA-256 dell’intero disco sorgente identico prima/dopo.

ISO locale verificata: SHA-256 `eba5a5481d8f8b5457784b8564dc5b0c835331636ebe44b8cd88f503360e3102`. Artefatto in scratch esterno, non una release né un backup persistente dell’ISO.

## M8.2a — non più soltanto carrier di compressione

`tests/make-apple-volume-fixtures.py` costruisce strutture on-disk HFS+/HFSX e APFS v2 senza importare i reader di prodotto. `tests/test-apple-volumes.sh` esercita i reader completi: catalogo/B-tree, object map e albero APFS con nodo interno/confine primario uguale, directory annidate, case sensitivity, equivalenza canonica Unicode, symlink, file decmpfs inline, stream da 70.123 byte, letture tra cluster/EOF, listing paginato, errori I/O/OOM e rifiuti dirty/encrypted/metadati corrotti.

Sono **fixture strutturali scritte a parte**, non immagini prodotte da mkfs/macOS o certificate da fsck. Il superamento non prova la compatibilità con tutti i volumi Apple reali. I test di carrier restano distinti dai test di filesystem.

## M8.3a — correzione guidata dal fallimento live

Il primo attach live da FAT32 non ha prodotto l’esito entro il timeout. I registri QEMU mostravano il thread nel polling NVMe e un altro thread in attesa del gate filesystem. La lettura posizionale ripercorreva ripetutamente la FAT senza cache. La prova live, non i soli PASS host, ha quindi motivato la correzione.

`ForeignFs` ora offre una cache FAT **opt-in da 8 KiB, a due vie**, più un cursore di catena che conserva anche lo stato del rilevatore di cicli. `ImageSource` la abilita soltanto **dopo** che `vol_source_open` ha acquisito la vista stabile e bloccato le modifiche della partizione. I reader generici non immutabili restano senza cache. Rimontare azzera entrambe le cache; cambiare file o tornare indietro resetta il cursore. Restano controlli su cicli, EOF, bounds e fallimenti di riempimento.

`tests/test-foreignfs-cache.sh`: nella fixture FAT16 la stessa lettura finale richiede **5.000 → 3 callback di lettura**; rilettura con catena già risolta una sola callback dati. Verificati byte esatti, rewind, cambio file, ciclo a due cluster, visibilità della corruzione nel modo predefinito e failure di I/O. È un conteggio I/O sintetico, **non un benchmark di latenza né la soluzione del problema IRQ-off**.

Dopo la correzione il test live M8.1 è passato integralmente. Ripetute anche le regressioni RW FAT32/exFAT/NTFS/TMCFS2 normali/sanitizzate con fsck indipendenti: PASS.

## Sicurezza e checkpoint

- Input/HID e hash M0 storici non modificati. M0 PASS: 563 file byte-locked + 5 integrazioni bulk esplicite, pin input invariati.
- Build completa pulita di app/kernel/Recovery/EFI/volumi/ISO riuscita, con warning; non dichiarata warning-free.
- Inventario UI generato aggiornato; nessun refresh del contratto protetto M0.
- Nessun bump versione, release, upload o push finale. Il git-dir esterno storico non è stato ripristinato; nessun nuovo commit dichiarato.
- Log, screenshot finali e fingerprint conservati nella cartella `evidence-subblocks/`; fixture grandi e artefatti di build restano fuori dal workspace.


### Esito live M8.2a

Sulla medesima ISO retail, `image8_manager_guest.py --apple-only` ha collegato le due immagini HFS+/APFS dal FAT32 esterno, letto `hello.txt` nei due filesystem tramite il comando nativo `cat`, riconosciuto sul framebuffer il contenuto `APPLE_VOLUME_PROOF`, scollegato ogni immagine e verificato l’inventario finale vuoto. SHA-256 dell’intero disco esterno invariato prima/dopo. I nomi APFS con spazio sono stati percorsi realmente dal Terminale. Questo chiude il **gate delle fixture strutturali**, non la compatibilità Apple generale.

### Ordine successivo vincolante

1. **M8.3b:** affrontare la decodifica ripetuta e i lunghi tratti IRQ-off senza cambiare gli handler input/HID o abilitare ingenuamente gli interrupt con lock ricorsivo posseduto dalla CPU; testare pin/freeze/stack/rollback con sorgenti annidate e snapshot.
2. **M8.2b / corpus reale:** ampliare le fixture provenienti da formatter/macOS e le funzioni avanzate, mantenendo gli errori espliciti per varianti non implementate.
3. **M8.4:** matrice finale aggiornata; non ricompilare/rieseguire indiscriminatamente i gate invariati a ogni checkpoint. Conservare provenienza e fingerprint; ripetere i gate influenzati dalle modifiche.
4. Solo dopo la chiusura complessiva: commit/push finale, release, backup indipendente e video richiesti. Nessuna attività continua automaticamente dopo questo checkpoint.


## M8.3b — perimetro ampliato esplicitamente dall’utente

La richiesta successiva riunisce qui **tutti** i residui indicati, senza esclusioni implicite. M8.2b è ora una voce storica rinviata qui, non un secondo blocco che consenta di dimenticarli.

| Sotto-voce | Ambito e criterio di chiusura | Stato |
|---|---|---|
| **M8.3b.1 — latenza delle decodifiche** | Evitare il decode completo ripetuto a ogni finestra; stato/cache limitati, validazione integrale prima di pubblicare dati da sorgenti immutabili, seek e rollback, prove conteggi I/O/CPU e guest | Parziale: cursore per tutti e cinque i codec, incluso LZFSE; 18 casi cursore (anche 129 MiB), 46 manager e 45 comandi live PASS. Costi iniziali/seek/revalidazione e corpus esteso aperti; vedere `M83B-LZFSE-LIFETIME.md` |
| **M8.3b.2 — reattività e lifetime** | fs_gate/IRQ-off, pin/freeze, sorgenti annidate e snapshot, stack e allocatore, rollback e concorrenza; nessuna modifica agli handler input/HID | Parziale: pacchetto gate task-owned/FIFO, wait/preemption, kill/unwind e lock ordering implementato; gate host, UP con input e 129 MiB, SMP 45 comandi PASS. Restano IRQ-off fisici/fault e stress esteso; vedere `M83B2-GATE-PREEMPTION.md` |
| **M8.3b.3 — funzioni Apple avanzate** | APFS sealed/Fusion/checkpoint tree/snapshot/firmlink; HFS journal dirty/hardlink directory/alias/FastUnicodeCompare completo; LZBITMAP; corpus indipendente con contenuti verificati | Aperto; cifratura/password resta esclusa per scelta già concordata |
| **M8.3b.4 — segmenti/NDIF** | Identità e ordine segmenti, risoluzione e pin dell’intero insieme, decodifica e bounds; varianti legacy NDIF senza reintrodurre filesystem nativi legacy vietati | Aperto |
| **M8.3b.5 — namespace/NTFS** | Rimuovere i limiti PATHLEN/Dirent nel percorso concordato con migrazione coerente dell’ABI; attribute list, compressione e record NTFS oltre 4 KiB; niente troncamenti, ciphertext o dati compressi grezzi | Aperto |

Ordine operativo aggiornato: M8.3b.1 → M8.3b.2 → M8.3b.3–5, poi M8.4. Ogni sotto-voce conserva gate propri; i PASS M8.1/M8.2a/M8.3a non la chiudono automaticamente. Nessuna pubblicazione finale prima dei gate complessivi.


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
