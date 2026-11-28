# M8 — export corretto e DMG Apple autentici: avanzamento verificato

**M8 NON completamente verde. Nessun video finale o upload Drive.** Questo rapporto aggiorna i precedenti checkpoint soltanto con gli esiti verificati qui. Le varianti software mancanti rimangono requisiti, non vengono eliminate per dichiarare successo.

## Ricognizione documentale e pulizia

Inventariati ricorsivamente i **16 Markdown originali**, con dimensioni/SHA e **178 riferimenti residui**; riconciliazione corrente in **26 voci**. I vecchi «mancanti» già superati da implementazioni successive (gate, executor USB, namespace, checkpoint tree APFS, directory hardlink HFS, LZBITMAP e bootstrap MFT) non sono riproposti come assenti. I PASS delle vecchie ISO non sono convertiti automaticamente in nuovi PASS. Indice completo e stati: `evidence-m8-real-apple-export/all-markdown-scope-index.json` e `m8-current-reconciliation.json`.

Rimossi su richiesta **101 screenshot, 59.738.832 byte**, con verifica size/SHA prima della rimozione. Ricevuta: `SCREENSHOT-RIMOSSI-SU-RICHIESTA.json`. Asset, font, upload, sorgenti e oggetti remoti non eliminati. Le nuove prove persistenti non contengono immagini o archivi di immagini; i frame temporanei dei test restano nello scratch esterno.

## Due correzioni di produzione effettive

1. **Export exFAT** (`fs/exfat_export.c`): azzeramento e scrittura/readback fino a **64 KiB**, con due buffer heap delimitati, anziché flush durevole per ogni settore. Conservati write → flush → readback esatto, RMW dei settori parziali, nessun replay e pubblicazione della partizione per ultima. Test misura due flush per 128 KiB, massimo128 settori, vicini invariati e fault bounds/write/read/flush/readback corrotto.
2. **CRC UDIF IGNORE** (`storage/image8.c`): gli extent IGNORE sono letti come zero ma **esclusi dal flusso CRC blkx**, a differenza di ZERO. Il difetto è emerso sui DMG originali Apple: i CRC dichiarati coincidono con il calcolo indipendente Python/zlib soltanto escludendo IGNORE. Mantenuti CRC data fork/master, controlli stream/bounds e rifiuto delle corruzioni. Aggiunte regressioni all-IGNORE, IGNORE iniziale/intermedio/finale con RAW/ZERO, checksum errato e mantenimento dei byte zero in lettura.

I due parent di produzione sono confrontati con gli SHA del precedente checkpoint: exfat diretto pre-edit, image8 ricostruito e verificato byte per byte. `changes.patch`, `before.tar.gz`, `current-sources.tar.gz` e hash adiacenti consentono l'audit; non sono un commit o un backup Git indipendente. Nessun handler HID/input modificato.

## Host e artefatto correnti

| Gate influenzato | Esito verificato |
|---|---|
| ForeignFs RW/namespace/export + fsck | PASS normale e ASan/UBSan, incluse nuove asserzioni batch/fault |
| Parser/CRC immagini | **44 casi PASS**, O1/O2 sanitizzati |
| Manager, sorgenti, codec e filesystem | **76 casi PASS**, UBSan con stack reale / ASan memoria; rollback e pin inclusi |
| Lifetime FS2/manager/snapshot | PASS nelle due modalità |
| Corpus originale Apple | **4 esecuzioni PASS**, due DMG × UBSan/ASan, confronto integrale dei payload con 7-Zip |
| M0 attuale | PASS: **562 byte-locked + 6 estensioni storage già revisionate**, hash storici e pin funzioni input preservati |
| Inventario UI |185 file / 2.690 letterali; testo/ordine dei 24 letterali export e dei 19 di image8 invariati, aggiornate posizioni/metadata generati |
| Build completa live/Recovery/EFI/app | exit 0, **118 warning**, non warning-free |
| BaseSystem dalla ISO corrente | qemu-img autodetect DMG, decode intero identico,32 extent raw/FAT16 e contenuti Recovery verificati indipendentemente |

I sanitizer di queste prove immagini coprono codice e adapter del progetto, non gli oggetti codec upstream freestanding.

La vecchia matrice 52/52 è storica, pre-edit: non viene presentata come una nuova 52/52 sulla produzione modificata. Rieseguiti i gate influenzati sopra. Alla chiusura dei guest confrontati **1370 fingerprint** correnti, nessuna modifica sorgente/contratto durante la prova finale.

Artefatti esterni, non release:

- ISO SHA256: `3989621e6551c239b149d4613da7173330162013d537727d7959840a40fc5546`
- kernel.debug: `8a1688cef4665073888a71f54bcc44fb8d2f64482b20fdda978b8d156abe1f84`
- KernelCache: `45f4d9470cfd5373dfd99838befcb93924d591f2f1eefac501455ccba732f383`
- BaseSystem estratto: `a7445e64a2cc07b0ffdf2f45fa841c4f953518e01c8799b74220cc7ff7471db2`

## Apple autentici: contenuti verificati, non solo firma

Download originali invariati da URL pubblici Apple, provenienza/headers/hash in `apple-originals/provenance.json`. Usati soltanto come fixture esterne di interoperabilità; **nessun font installato/integrato, nessun DMG/pkg/font ridistribuito** nel progetto o nelle evidenze.

| DMG Apple | Byte | SHA256 originale |
|---|---:|---|
| SF-Mono.dmg |1.605.572|`6d4a0b78e3aacd06f913f642cead1c7db4af34ed48856d7171a2e0b55d9a7945`|
| NY.dmg |5.501.470|`1c2eedb4526cc0f326f8b7ea978f5a433756476a2c8c56072537608edb88f8f4`|

Riferimenti estratti separatamente con 7-Zip e confrontati integralmente con i reader di produzione:

- `/SF Mono Fonts.pkg`,855.442 byte: `b0dff12597c87812c964d5888f55952030a268a2134689c817fef750dd77ef45`.
- `/NY Fonts.pkg`,4.747.825 byte: `c57c7330fd7eed38899f7fa568d5b55c895c3819c228efe04aa2bf38692d85ce`.

Nei guest retail, **17 comandi per modalità**, soltanto tastiera/azioni reali e framebuffer, Terminale pulito prima di ogni comando: verify file, attach, vera Apple Partition Map/HFS+, listing e SHA dell'intero payload, rifiuto unmount della sorgente pinnata, verify disco, detach, copia deliberatamente corrotta rifiutata, inventario vuoto e shutdown. SHA dell'intero backing invariato in ogni modalità.

| Modalità | Comandi PASS | Massimo Enter→pixel osservato |
|---|---:|---:|
| live | 17 | 133.693 s |
| installed | 17 | 37.154 s |
| recovery | 17 | 59.327 s |

Sono due DMG **HFS+ UDIF**, non un corpus universale APFS/macOS né una certificazione hardware. I tempi includono TCG/QMP/cattura/pixel; nessun confronto di latenza fra macchine fisiche.

## Installato, export, chooser e Recovery

- **Installazione GUI corrente PASS**: target non formattato dall'host, import account/documenti, boot NVMe senza ISO, snapshot/restore reali, Recovery interna/reinstallazione con SHA intera partizione dati invariata e coldboot finale. Questa nuova prova è512 byte; i 4Kn precedenti restano storici.
- **Export guest completo PASS**, entro gli stessi 240 s per ciascuna conferma: Terminale da volume nativo esterno e Utility Disco da snapshot creano due **nuove vere partizioni exFAT**. fsck indipendenti accettano entrambe e i tre filesystem esterni scritti; source nativa e partizione destinazione preesistente byte-invarianti. Nessun semplice aumento del timeout per dichiararlo risolto.
- **Chooser specifico PASS**: selezione integrale del nome tramite Command+A, titolo esatto del nuovo file, SHA128 KiB su output appena pulito e ulteriore hash dopo coldboot.
- **Gate completo pulito UI/paginazione/backup: NON PASS**. Quattro asserzioni UI superate, poi attesa spegnimento scaduta a20s prima di Recovery. La cattura finale mostra echo BEFORE_LOCAL_BACKUP ancora sulla riga di comando: causa della mancata esecuzione/completamento non stabilita. Il context manager ha chiuso la VM; nessuna VM orfana residua. Non attribuito a un guasto HID dimostrato e nessun handler modificato.

**Tentativo precedente non nascosto:** la prima correzione del vecchio chooser aveva inserito un nome nel punto del caret e poteva riconoscere un hash vecchio ancora a schermo. Quel PASS salvataggio è invalidato; l'esecuzione complessiva è uscita124 al budget totale1200 s, non PASS. VM orfana del timeout terminata esplicitamente. Ora i test usano Command+A e Command+K, controllo del nome esatto nel gate specifico e output fresco. Ricevuta d'invalidazione e log conservati, senza abbassare le asserzioni.

**Backup Recovery separato PASS:** sulla stessa clone senza ulteriori scritture host, un follow-up distinto ha verificato hash della copia128KiB, scrittura+lettura esplicita del marcatore, creazione copia locale dalla Recovery interna, modifica installata, restore da Recovery e coldboot con account/documento/file128KiB/snapshot validi. Questo test usa il driver QA esterno già adottato dai test Apple, con pressione tasti di70ms anziché40ms; nessun driver/input guest modificato. Non è una riesecuzione di Finder/picker né trasforma il gate completo fallito in PASS. Ricevuta: `chooser-clean-qa/backup-followup-result.json`.

## Prestazioni: misurate, NON chiuse

35 campioni CPU host O2 non sanitizzati (5 ripetizioni per 7 codec/dimensioni), controllo byte, input/allocazioni, rewind/errori/OOM. I tempi di CPU escludono il confronto dati; il processo host può essere concorrente a QEMU. Oggetti codec e codice effettivi, non encoder simulati.

| Caso | Validazione mediana CPU ms | Decode completo incrementale CPU ms | Vantaggio prime 8 finestre, validazione inclusa |
|---|---:|---:|---:|
| adc | 22.59 | 12.57 | 2.28× |
| bzip | 423.81 | 405.50 | 6.49× |
| large-lzfse | 1637.71 | 1297.81 | 6.34× |
| large-zlib | 471.69 | 143.95 | 2.26× |
| lzfse | 51.02 | 40.82 | 5.73× |
| xz | 30.20 | 19.89 | 4.83× |
| zlib | 15.63 | 5.37 | 2.48× |

Questi vantaggi rispetto alle stesse 8 finestre stateless **non** eliminano il costo iniziale o i miss/run-switch nel guest. Nel corpus reale il massimo osservato arriva a133,693s; non è fluidità certificata né un budget prestazionale chiuso.

Tempi delle pagine del gate completo (click→pixel, emulazione, non FPS):
- files: 17 passaggi, minimo 5.356 s, mediana 19.130 s, massimo 35.877 s.
- picker: 17 passaggi, minimo 4.701 s, mediana 20.670 s, massimo 42.138 s.
- snapshots: 2 passaggi, minimo 0.641 s, mediana 0.643 s, massimo 0.645 s.

Le pagine costose sono un residuo prestazionale reale da affrontare, non rese «verdi» dal loro esito funzionale.

### Diagnosi paginazione e prototipo non integrato

Un contatore host sul codice FS2 corrente, volume di test aperto **O_RDONLY** e callback di scrittura/flush che abortiscono, misura la lettura di ogni prefisso ripetuta da `fs2_list` tramite `tmc2_readdir`. Per la pagina18 (skip1088) occorrono **4.415letture da16KiB, 72.335.360byte**; non sono letture del solo elenco finale. Costo CPU host misurato separatamente, non il tempo del guest.

Un **prototipo soltanto esterno** visita i blocchi dell'albero una volta per pagina, mantenendo ordine/skip/cap: tutte le18pagine confrontate voce per voce, byte per byte, con l'enumerazione corrente. Pagina18: **16letture** anziché4.415; CPU host0,781s contro0,00285s in questo campione. È evidenza diagnostica, **non un miglioramento già presente nella ISO**. Mancano integrazione, fault/OOM, overlay della root, snapshot, concorrenza e accettazione guest; nessun nuovo PASS prestazionale di produzione. CSV e C riproducibili nelle evidenze.

## Restano bloccanti nel perimetro richiesto

- **APFS:** sealed/hashed-fext tree, Fusion, snapshot APFS veri e firmlink; non confonderli con snapshot nativi FS2.
- **HFS:** vista coerente/replay non distruttivo di journal dirty, Finder alias e ulteriori metadati speciali/corpus reali. Hardlink directory/FUC/LZBITMAP già implementati rimangono distinti.
- **Contenitori:** NDIF con resource fork esterno/AppleDouble, MacBinary I, descrittori distribuiti tra segmenti/ulteriori naming e varianti storiche.
- **NTFS/namespace:** stream nominati e combinazioni residue liste/stream/corpus; limiti nomi persistenti nativi 47 byte e compatibilità eseguibili ABI non spariscono allargando la namespace foreign.
- **Performance/matrice finale:** prima validazione/seek/revalidazione, working set e paginazione; completare la regressione influenzata da ogni ulteriore modifica e l'accettazione integrata residua. Accettazione fisica separata, mai simulata come eseguita qui.

**Rifiuto sicuro ≠ supporto implementato.** La ricognizione Markdown non cambia il perimetro e non colora di verde le funzionalità assenti.

Nessun nuovo commit/push, incremento versione, release/GitHub, Vercel, video o upload Drive. La richiesta del video italiano M8 resta subordinata al vero completamento; non viene consegnata una vetrina che dichiari M8 completo prima dei gate.
