> **Aggiornamento corrente — M8.3b.6 USB:** implementati esecutore unico e rimozione dello Spin esterno sulle attese BOT; build completa e 8 prove QEMU PASS sulla stessa nuova ISO, preservando i pin HID/input. [Rapporto USB](M83B6-USB-EXECUTOR-INTEGRATO.md). Le voci più sotto che dicono «Spin USB ancora da implementare» descrivono il checkpoint precedente; resta aperta l’accettazione su hardware fisico e la matrice M8 completa, non l’esistenza dell’intervento software.

> **Checkpoint corrente successivo — ABI namespace estesa.** Vedi **[M83B5-NAMESPACE-ABI-INTEGRATO.md](M83B5-NAMESPACE-ABI-INTEGRATO.md)** e `evidence-m83-namespace/manifest.json`. Le sezioni precedenti restano storiche: `PATHLEN=144` / `Dirent.name[48]` non descrivono più l’ABI corrente. La nuova ABI è 2048/1021 byte; i formati nativi persistenti rimangono 48 byte e richiedono valutazione separata. Nessuna chiusura globale M8.3b/M8.4.

# M8 — rimozione limiti immagini: implementazione in corso

## Regola di accettazione

Richiesta attiva: rimuovere **una per una tutte le limitazioni funzionali** del precedente documento, poi test finale e commit. RAW/IMG/ISO9660/DMG compressi, anche >128 MB, HFS/HFS+/HFSX/APFS in sola lettura; cifratura/password escluse.

**M8 NON concluso; supporto universale DMG/APFS NON raggiunto.** “Implementato” nelle tabelle significa codice scritto e compilato, NON una verifica funzionale. Non sono stati avviati nuovi test host/sanitizer/guest dell’estensione. I PASS storici appartengono al vecchio backend.

Commit di sicurezza richiesto successivamente: **`558d813d4481449344a5d5c84b71212b35605f8a`**, creato e pushato su `main`; SHA remoto verificato. È un checkpoint **WIP**, non una release. Il precedente main era `2c3146adc4c0c3e128891005f6f13d125a8c0a4d`. Le aggiunte descritte nel checkpoint in fondo sono successive al commit di sicurezza e ancora non committate. Nessuna nuova release, ISO, backup indipendente o deployment. La vecchia ISO candidata non contiene questa estensione e non è distribuibile come risultato corrente.

## 1. Limiti numerici e sorgenti

| Limitazione precedente | Intervento nel codice | Accettazione |
|---|---|---|
| Caricamento integrale e cap totale 64/128 MiB | File backing posizionale, cache sorgente/decodificata da 64 KiB, niente copia integrale dell’immagine | Da fare |
| Indirizzamento immagini limitato a 16 TiB | Range di byte u64 a settori interi; `partition_scan_image` separato dalla policy dei dischi fisici scrivibili | Da fare |
| Due immagini simultanee | Registro immagini collegato dinamicamente, enumerazione `IMAGE_NEXT` | Da fare |
| Otto slot comuni per immagini | Registro block-device estensibile a pagine, slot immagini scollegati riutilizzabili; tombstone fisici non riutilizzati | Da fare |
| 16.384 run DMG | 128 run inline più radix tree di pagine allocate a richiesta; accesso u64, heapsort e ricerca binaria | Da fare |
| XML massimo 16 MiB | Parser XML/base64 in streaming, bounds sulla regione dichiarata senza tetto XML provvisorio | Da fare |
| Finestra input LZFSE massima 1 MiB | Input iniziale 64 KiB, crescita per il blocco FSE codificato richiesto; storia 256 KiB e output a finestre | Da fare |
| Dizionario XZ/LZMA2 massimo 4 MiB | Intero range uint32 dichiarabile dal formato; esaurimento RAM riportato come errore | Da fare |
| Solo bootfs/TMCFS2 di avvio | `ImageSource`: reader privato boot/native/snapshot e viste stabili RO dei volumi esterni; TMCFS2 indipendente, ForeignFs indipendente, ISO/HFS/APFS con stato locale | Da fare |
| FD esterni invalidati da `vol_refresh` | Copia persistente della geometria della partizione, pin sorgente, freeze scritture, guardie unmount/eject e writer preesistenti | Da fare |
| Snapshot rifiutati | Pin snapshot e protezione cancellazione/sostituzione della copia locale; guardie ripristino per sorgenti native | Da fare |
| Immagini annidate rifiutate / guardia provvisoria di profondità 16 | Dipendenze verso immagini già pubblicate; guardia di rientro per sorgente contro cicli reali; stack supervisor dedicato da 64 KiB per ogni sorgente, senza ricorsione sullo stack syscall da 16 KiB | Da fare |
| ForeignFs usabile solo FAT32/exFAT/NTFS | Aggiunti FAT12 e FAT16, root directory fissa, entry FAT12 packed, FAT16, FAT32 con selezione FAT attiva | Da fare |
| Espansione NTFS limitata a 64 run | Lettura diretta dei mapping pairs codificati, conservando quelli MFT; nessun array espanso di 64 run o cap provvisorio VCN a 2^40 | Da fare |

`image_memory` usa heap per piccole allocazioni e span di pagine fisiche per workspace grandi. Le allocazioni possono fallire per RAM insufficiente o frammentazione: non sono una garanzia di poter decodificare un dizionario arbitrariamente grande su qualsiasi macchina. L’allocatore e il trampoline di stack richiedono ancora verifica funzionale, contabilizzazione memoria e stress/concorrenza.

La policy di capacità dei filesystem nativi **scrivibili** e dei dischi fisici non è stata allargata per aggirare i loro contratti. Il limite u64 è quello dell’ABI, non una promessa di volumi di tale dimensione collaudati. L’API parser senza allocatore resta utilizzabile solo per mappe inline; il manager reale e il test storico aggiornato usano l’API allocante, con release anche dopo parse fallito.

## 2. Contenitori e codec

| Voce | Stato codice | Residuo |
|---|---|---|
| RAW/IMG/ISO file-backed | Implementato | Verificare >128 MB e >16 TiB con sorgenti sparse/sintetiche |
| UDIF v4 a segmento singolo, multi-blkx XML | Implementato | Compatibilità produttori, offset data-fork tra tabelle e corruzioni da verificare |
| Plist binario `bplist00` | Aggiunto parser posizionale di offset/object/ref table e schema resource-fork → blkx → Data, senza caricare il plist intero | Fixture indipendenti e malformed/cicli/range da verificare |
| UDIF con sole mappe nel resource fork | Aggiunto parser resource map `blkx`, reference a 24 bit e payload `mish` length-prefixed | Fixture indipendenti e bounds da verificare |
| ADC / zlib / bzip2 / LZFSE-LZVN / ULMO XZ-LZMA2 | Implementati | Tutti da verificare sul backend corrente, incluse grandi finestre/dizionari |
| Lunghezza/consumo input/fine stream | Implementati; Adler32 zlib, CRC blocco/stream bzip2, XZ CRC32/CRC64/SHA256 | Negative e truncated fixtures da verificare; ADC/LZFSE non hanno checksum di stream equivalente |
| Checksum UDIF data-fork / blkx / master | Implementata verifica CRC32 streaming, composizione dei run zero, metadati checksum paginati; `hdiutil verify file` / `diskN`, verifica dichiarata prima di attach | Host indipendenti O1/O2 ASan/UBSan PASS; algoritmi assenti/sconosciuti non certificati, guest manager ancora da verificare; CRC non è autenticazione |
| Segmenti UDIF multipli | **Non implementati** | Aperto: risoluzione segmenti, identità e pin dell’intero gruppo |
| NDIF e ulteriori varianti legacy del contenitore DMG | **Non implementati** | Aperto; non confondere con i filesystem nativi legacy rimossi, che restano vietati |
| Cifratura/password | Esclusa per scelta utente | Non da implementare nel perimetro concordato |

Metadati sovrapposti, overflow, troncamenti e codec sconosciuti devono continuare a fallire esplicitamente. Non eliminare le guardie di corruzione per far risultare un attach riuscito.

Dipendenze originali upstream, pin e SHA-256 per file in `vendor/{zlib-1.3.1,bzip2-1.0.8,lzfse,xz-embedded}/ORIGIN.json`; licenze in `licenses/`. Nessun codice GPL dei reader Apple adottato. `tools/build-image-codecs.py` ricompila decode-only con allocatori nativi.

## 3. Filesystem e namespace

### HFS / HFS+ / HFSX

Implementati: driver RO, wrapper embedded, catalogo B-tree, nomi MacRoman/UTF16 → UTF8, data fork, resource fork accessibile come `file/..namedfork/rsrc`, extents-overflow distinti per tipo fork. Il bootstrap dell’extents file può ora cercare overflow attraverso il prefisso già indirizzabile; rifiuta cicli reali e usa buffer separati per non sovrascrivere nodi esterni parzialmente letti.

Ancora aperti:

- hardlink di directory (quelli di file ora implementati); restanti metadati privati speciali;
- decmpfs LZBITMAP (tipi 13/14), varianti dedup/ulteriori tipi non implementati; i tipi 1/3/4/7/8/9/10/11/12 ora hanno un reader, ancora non collaudato;
- alias Finder; symlink ora risolti con espansione confinata al volume e guardia ELOOP;
- tabella ignorable/FastUnicodeCompare HFS esatta: aggiunta decomposizione Unicode 3.2 versionata con eccezioni HFS e lower-case Unicode, ma non è ancora equivalenza completa del confronto Apple;
- journal replay non distruttivo o vista coerente di volumi dirty; attualmente tali volumi sono rifiutati;
- bootstrap overflow complessi da validare. La guardia corrente contro catene di dipendenza patologiche non dimostra copertura di qualsiasi frammentazione.

La dimensione dei nodi è validata contro il campo u16 e le potenze di due del formato; il massimo 32 KiB non è una policy sulla dimensione totale dell’immagine. Il percorso `..namedfork/rsrc` ora seleziona il resource fork anche per i file compressi senza applicare la decodifica del data fork; richiede ancora verifica su volumi reali. Non dichiarare già universale il supporto decmpfs.

### APFS

Implementati: reader APFS v2 RO, Fletcher metadati, checkpoint NX lineari, OMAP fisico `(OID,XID)`, mappe volumi/oggetti, B-tree, inode/directory, data stream, extent e sparse extent espliciti, stream ID clone. Il contenitore espone ora nomi reali dei volumi se rappresentabili e univoci; gli alias stabili `/Volume N` restano validi. Etichette troppo lunghe, duplicate o ambigue usano l’alias, non un nome troncato.

Ancora aperti:

- volumi sealed, hashed/fext tree;
- Fusion e checkpoint descriptor tree;
- snapshot e firmlink;
- LZBITMAP decmpfs 13/14 e ulteriori varianti di file speciali; xattr embedded/stream, resource fork e symlink hanno ora un reader;
- normalizzazione/case-fold APFS: implementati con dati Unicode 9 versionati e riordino delle combining class, non ancora verificati su fixture APFS reali e casi limite;
- nomi completi nella UI invece del fallback ai 47 byte della directory ABI;
- lookup/read: il walker ora pota i sottoalberi per `(object ID, record type)`, con controllo dell’ordine e inclusione dei confini uguali; rimangono da verificare correttezza/prestazioni e da ottimizzare le scansioni degli extent dello stesso stream.

L’esposizione di slot NX con volume non supportato deve dare un errore esplicito, non una directory apparentemente vuota. La cifratura resta esclusa.

### FAT / exFAT / NTFS / TMCFS2 / ISO

- Contenuti IMG FAT32 ed exFAT: percorsi RO esistenti, nuovo backend ancora non collaudato. Aggiunto preflight reale con mount/root del reader indipendente, non solo firma.
- FAT12/FAT16: aggiunti anche al reader indipendente delle sorgenti esterne; da verificare root fissa, catene, confini FAT12 e alias.
- NTFS indipendente: rimosso il cap di 64 run, ma **attribute list, compressione NTFS e record oltre 4 KiB restano aperti**. Non è ancora una sorgente NTFS universale. Non restituire ciphertext o dati compressi grezzi.
- TMCFS2: preflight reale mount/root RO aggiunto anche all’attach, rispettando i limiti del formato nativo.
- ISO9660/HFS/APFS: preflight reale dei reader, non solo signature probe.
- Apple Partition Map: inventario RO, nessuno spazio libero/installabile sintetizzato; installer rifiuta APM. Nessuna migrazione o modifica dei filesystem nativi legacy.
- La namespace ABI resta `PATHLEN=144`, nomi Dirent da 48 byte: **limite non rimosso**. Non dichiarare copertura trasparente di tutti i nomi Apple/NTFS.

## 4. Reattività e altri requisiti M8 ancora aperti

- Le finestre decodificate richiedono ancora decodifiche complete ripetute del run per garantire validazione della fine stream: CPU/latency da risolvere, non soltanto RAM.
- `fs_gate` resta IRQ-off. Stack separati e callback fuori da `disk_lock` non rendono automaticamente reattivo l’input durante una grande scansione/decodifica. Non modificare gli handler HID/input per mascherarlo.
- Thumbnail del contenuto trascinato: aggiunto `desktop/drag_preview.c`, cache letta una sola volta al drag-ready, immagini BMP/QOI, testo reale e nomi effettivi dei primi elementi della cartella. Disegno senza I/O per frame, fallback all’icona originale per formati/risorse non disponibili. PNG/JPEG non decodificati da questo componente: usano il fallback. Compilato/linkato, non ancora verificato graficamente/guest o con lo stress input.
- USB sidebar/Espelli hanno prove storiche, ma la matrice integrata finale USB TMCFS2/exFAT/NTFS/4Kn, stress/fault, live/Recovery/installato e prestazioni resta aperta.
- Inventario nuove stringhe UI, versione finale, release GitHub ISO/checksum, backup indipendente e video solo M8 su Drive: dopo i gate, non Vercel.

## 5. Compilazione effettuata — NON test finale

Log esterno più recente: `/var/tmp/tmc-image8-implementation/compile-link-checkpoint.log`.

- Compilate 17 unità freestanding, inclusi `image_source`, `image_memory`, allocatore kernel e `arch/image_stack.S`; ricompilate le dipendenze codec con i nuovi simboli malloc/free.
- Link **incrementale** del kernel riuscito usando per le unità invariate gli oggetti della precedente build completa. Successivo ricompila/relink dei preflight ForeignFs/TMCFS2 riuscito. Non è una build completa riproducibile del prodotto o una nuova ISO.
- `build.sh` include i nuovi file tramite glob `arch/*.S`, `fs/*.c`, `storage/*.c`.
- Analisi `-fstack-usage` eseguita per source/HFS/ForeignFs/manager; non è prova di corretto cambio stack, guard page o stress guest.
- Adattato il test parser storico all’API allocante e alla release dei run; **non eseguito**. Nuove fixture indipendenti per tutte le estensioni ancora da completare.
- Ultimo ricompila dei mapping sparse NTFS, header, reader Apple, sorgenti e parser completato senza diagnostiche; kernel rilinkato incrementalmente. Fixture host storica compilata ma **non eseguita**. Questo checkpoint include quindi anche gli ultimi ritocchi.

Nessun nuovo test funzionale, ASan/UBSan o guest dell’estensione. Il solo commit/push nuovo è quello di sicurezza `558d813`, precedente alle aggiunte qui sotto. Workspace circa 70,7 MB, sotto 128.000.000 byte. Oggetti/log esterni, nessuna fixture grande nel workspace.

## Ordine di prosecuzione

1. Chiudere le voci funzionali ancora aperte delle sezioni 2–4, senza cambiare i requisiti o cancellare le limitazioni dalla documentazione come surrogato dell’implementazione.
2. Verificare sorgenti/pin/write freeze, stack dedicati e allocatore, lifetime dei run e rollback; completare fixture indipendenti.
3. Solo dopo il completamento richiesto: test host/sanitizer, build completa, guest live/Recovery/installato, matrice USB, prestazioni e regressioni grafiche/input.
4. Solo con i gate superati: commit/push e successiva pubblicazione 10.3 secondo la richiesta utente.

## Checkpoint dopo il commit di sicurezza — ancora non accettato

- `hfs.c`: hardlink di file secondo TN1150 (`iNode` + link reference e data creazione della cartella privata), directory privata con quattro NUL riconosciuta e nascosta; symlink volume-relative; non più cap a 64 componenti per directory ordinarie. Dimensione degli hardlink risolta fuori dal callback del catalogo, senza sovrascriverne il buffer. Gli hardlink di directory rimangono aperti.
- `hfs.c`: attributes B-tree, xattr inline e fork con extension extents; decmpfs tramite gli stessi carrier di APFS; resource fork leggibile separatamente.
- `apfs.c`: ricerche per range primario al posto della scansione dell’intero filesystem; xattr embedded e data-stream; symlink confinati al volume, resource fork e decmpfs; dimensione decompressa validata contro l’inode quando disponibile.
- `apple_compression.c`: carrier posizionali per tipi decmpfs 1/3/4/7/8/9/10/11/12. Le letture in resource fork decodificano soltanto i chunk interessati da 64 KiB, con fine stream/lunghezze/bounds; i tipi sconosciuti sono rifiutati, non restituiti come plaintext. Il primo decoder inline LZVN allocava tutto l’input/output; sostituito nel checkpoint successivo con input da 4 KiB e history/output da 128 KiB complessivi, più strutture di stato. Rimane possibile il fallimento delle allocazioni.
- `image_codecs.c`: riuso dei decoder zlib/LZFSE per lunghezze non multiple di settore; decoder LZVN raw; nessun cambiamento alle sorgenti upstream.
- `apple_unicode.c`/`unicode_data.h`: dati Unicode 3.2 e 9 da fonti ufficiali, generatori deterministici, URL/SHA-256 in `vendor/unicode/ORIGIN.json`, licenza inclusa. APFS normalizza/case-fold secondo i flag; HFS mantiene le eccezioni di decomposizione TN1150. Non è ancora collaudo della piena compatibilità Unicode Apple.
- Thumbnail di contenuto implementata nel compositore; handler hardware HID/input invariati.
- Aggiunto harness `tests/test-apple-ro-features.sh`: fixture indipendenti per nove carrier, cross-chunk/EOF/corruzione Adler32, Unicode versionato e espansione link. **Scritto e compilato, non eseguito**. Non sostituisce fixture HFS/APFS reali o il test finale M8.
- Log `/var/tmp/tmc-image8-implementation/post-safety-compile.log`: compilazione freestanding, link incrementali kernel e desktop, compile/link harness host e controllo sintattico shell riusciti. Il primo link dell’harness mancava dello stub `retail_stop`; aggiunto, poi link riuscito. Nessuna build completa/ISO o esecuzione funzionale.

**Restano aperti** algoritmi checksum UDIF diversi da CRC32, compatibilità/guest della nuova verifica, segmenti/NDIF, sealed/Fusion/checkpoint tree/snapshot/firmlink APFS, journal HFS dirty, hardlink directory/alias Finder/FastUnicodeCompare completo, LZBITMAP, namespace lungo e funzioni NTFS citate sopra, latenza dei run DMG grandi e matrice finale M8. Nessuna di queste voci viene considerata completata per il solo fatto di aver compilato altre funzionalità.


## Checkpoint attuale — CRC UDIF, LZVN streaming e test di componente

Questo paragrafo aggiorna gli stati storici «non eseguito» sopra; **M8 resta incompleto**. La richiesta «completa poi test» non viene reinterpretata come autorizzazione a chiudere il macroblocco dopo test parziali. Quelli eseguiti qui sono controlli di componente e regressione, non il collaudo finale.

### Implementazione aggiunta

- CRC32 IEEE: data fork codificato, output logico di ciascun `blkx`, master sui checksum delle mappe in ordine di metadati. Mappe checksum paginabili e liberate anche dopo fallimento parziale. Run zero/ignore verificati senza scansionare materialmente terabyte di zeri. Algoritmi sconosciuti e checksum assenti non vengono dichiarati verificati.
- `hdiutil verify` su file o immagine collegata; l’attach verifica tutti i checksum dichiarati supportati prima di pubblicare il device. Può richiedere una scansione completa: **latency IRQ-off ancora irrisolta**, nessuna promessa di reattività sotto carico.
- LZVN raw inline con finestre scorrevoli, non più allocazione dell’intero file; controlli di lunghezza/fine stream/distanza e fallimento esplicito per risorse insufficienti.
- Miniature: controlli header BMP rafforzati, UTF-8 scalare rigoroso e wrapping senza spezzare code point. Test reali di BMP/QOI/testo/cartelle, oltre al fallback icona storico.
- Rimossa la restrizione della CLI a `disk0`–`disk7`: parsing fino al limite signed-int dell’ABI, esistenza e permessi demandati al kernel; suffissi/overflow/negativi rifiutati.

### Risultati eseguiti

| Controllo | Esito e confine |
|---|---|
| `test-image8-checksums.sh` | 19 casi per O1/O2, ASan/UBSan: sei tipi run, XML/plist binario/resource fork, XML >16 MiB, 200 tabelle, 20.000 run, 17 TiB zero sintetici, run decompresso 129 MiB, corruzioni distinte e boundary allocazioni/cleanup |
| `test-apple-ro-features.sh` | Normale + ASan/UBSan: nove carrier decmpfs, Unicode/link, LZVN >16 MiB con singola allocazione <=128 KiB, match sovrapposti e rifiuti negativi |
| `test-drag8.sh` | Normale + ASan/UBSan: composizione e damage restore icone/copy badge; contenuti BMP/QOI/testo/cartelle, clipping e ripristino clip, fallback errori, bilanciamento close, nessun I/O nel draw |
| `test-disk-identifier.sh` | O1/O2 ASan/UBSan: identificatori oltre 7, stringhe corte esatte, suffissi e overflow |
| `test-foreignfs.sh` | Normale + sanitizer: namespace RW FAT32/NTFS/exFAT/TMCFS2, mount/eject/rollback/export e fsck indipendenti; non prova del nuovo backing immagini runtime |
| `test-image8.sh` | O1/O2 ASan/UBSan: ISO indipendente e BaseSystem della nuova build; verifica CRC del vero UDIF generato, bounds/version/XML e contenuti |
| Build pulita | Ricompilazione completa da nuova directory esterna: app, kernel normale, Recovery, EFI, volumi e ISO locale. Exit 0, con warning: non build warning-free né guest acceptance |
| M0 e inventario UI | Dopo revisione delle stringhe e aggiornamento del solo inventario generato, PASS: 563 file byte-locked + 5 estensioni bulk esplicite; hash M0 originali e pin input invariati |

Le dipendenze codec freestanding non sono strumentate da ASan/UBSan nei test immagini/Apple. Nessun test dei soli carrier dimostra la navigazione corretta su volumi HFS/APFS reali.

Prove persistenti e fingerprint sorgenti/artefatti: `evidence-checksum-lzvn/manifest.json` e log accanto. I file ISO/oggetti sono esterni al workspace e **non persistono nei checkpoint**; gli hash non ne costituiscono un backup. Nessun nuovo commit/push, bump versione, release o caricamento. Il git-dir esterno del checkpoint precedente non è presente nell’ambiente attuale; la ricevuta di sicurezza storica rimane valida soltanto come ricevuta storica.

### Ancora da implementare/collaudare prima della chiusura

Segmenti/NDIF; sealed/Fusion/checkpoint tree/snapshot/firmlink APFS; replay journal HFS dirty e hardlink di directory; confronto HFS FastUnicodeCompare completo e alias; LZBITMAP; namespace lungo e funzioni NTFS già elencate; correttezza e lifetime di pin/freeze/stack/allocatore nel guest; costo decode ripetuto e fs_gate IRQ-off. Poi matrice finale live/Recovery/installato, USB TMCFS2/exFAT/NTFS/4Kn, fault/stress input, prestazioni e grafica. Non cambiare i requisiti e non cancellare queste voci per dichiarare M8 finito.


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
