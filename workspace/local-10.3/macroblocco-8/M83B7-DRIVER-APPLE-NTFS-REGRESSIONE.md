# M8.3b.7 — driver, Apple, contenitori e NTFS: implementazione e regressione corrente

## Stato operativo

**Non è una dichiarazione di completamento M8.** Questo rapporto distingue implementazione, prove software e accettazione fisica. Nessun nuovo commit/push, bump, release, upload o video.

Evidenze persistenti: `evidence-m83b7-current/manifest.json`, ricevute JSON, log gzip, genitori pre-edit, patch ricostruibile e archivio dei sorgenti modificati. Gli artefatti grandi restano esterni, non sono un backup indipendente.

Build corrente, completa e conclusa con exit 0, 118 warning:

- ISO: `/var/tmp/tmc-m8-final/current-build/tinymacOS-10.2.6-x86_64.iso`
- SHA-256 ISO: `7fd2e6d883679a15926aeb7856f9a9e906ff37d863b187700b1a358ea2aed49c`
- SHA-256 kernel.debug: `32fc5ff2160c696be11a98b50b0471b26d1321c2b9dbb17d89d9771c492d8add`

Le prove precedenti su altre ISO restano storiche. I risultati seguenti identificano questa build quando sono guest; i gate host compilano i sorgenti correnti. Verificati 1.029 fingerprint produzione/tool/vendor invariati durante la regressione originaria.

## Implementato e provato in questo pacchetto

### Driver e IRQ-off

- xHCI/EHCI: ripristino dell'IF ereditato **tra** callback timer/work, senza imporre IRQ-on quando il chiamante era IRQ-off. Non si dichiara un bound fisico universale dentro ogni singola callback.
- Stress host con 64 timer, entrambi gli stati IF, e 64 hrtimer EHCI: O1/O2 ASan/UBSan PASS. Il contratto bulk/input conserva sei eccezioni storage esattamente revisionate; non si riaprono facade USB/HID ritirate.
- Sulla ISO corrente, otto guest sequenziali **8/8 PASS**: storage, fs_gate/contesa, timeout e cancellazione+unplug, sia xHCI sia EHCI. Nessuna prova è stata eseguita su controller fisico.
- Input visibile durante l'attesa BOT: campioni 0,302–0,434 s; drain timeout 7,328/7,467 s; kill+unplug 6,195/6,215 s. Sono osservazioni QEMU, non soglie garantite hardware.
- Storage guest: 136 richieste completate, zero errori e zero rifiuti IRQ-off, per ciascun controller. Unplug/timeout deliberati sono verificati separatamente; non confonderli con errori inattesi.

### Apple

- APFS: checkpoint descriptor tree fisico, controlli type/subtype e fino a 100 slot volume. Fixture con lookup/lettura reali e fault; non solo riconoscimento firma.
- HFS+: directory hardlink risolti tramite private directory `dir_`; i file vengono realmente cercati/letti.
- LZBITMAP/ZBM: dipendenza MIT originale fissata a `2fcb0809f5879697c6f97df8058e9f7b1df96e0d`, adapter con input/history limitati; decmpfs 13 inline e 14 resource fork oltre ai carrier esistenti.
- Corpus indipendente upstream: 19 coppie encoded/decoded, mutazioni e OOM, anche decoder upstream strumentato con sanitizer. Limite buffer encoded 128 KiB; il contenuto complessivo può essere maggiore.
- HFS resource fork e APFS ResourceFork: file da 70.123 byte, boundary/OOM/EOF, O1/O2 sanitizzati. Questa suite strumenta reader/adapter; l'upstream è strumentato nella suite corpus separata.

**Non implementati/accettati:** APFS sealed/Fusion/snapshot/firmlink; HFS dirty-journal replay e alias. Un rifiuto sicuro non equivale a supporto. Compatibilità con corpus reale macOS più ampio ancora aperta.

### Contenitori e segmenti

- Set con data fork concatenati e un solo segmento metadata-bearing, inclusi stream compressi attraverso parti; ordine/identità/bounds/pin/cleanup verificati.
- NDIF `bcem` 10–12; MacBinary II/III con CRC; AppleSingle v1/v2 con dispatch e validazione delle entry.
- Casi manager/reader e prove guest includono lettura effettiva, annidamento, detach e protezione del backing.

**Non dichiarati supportati:** NDIF con resource fork esterno, AppleDouble, MacBinary I, descrittori distribuiti tra parti e tutte le varianti storiche. Non è supporto universale NDIF/DMG.

### Namespace e NTFS

- Mantiene la nuova ABI condivisa: PATHLEN 2048, NAMELEN 1021, stack Task 65536; formati nativi persistenti a nomi di 47 byte utili invariati. Non è migrazione automatica di vecchi eseguibili/formati.
- Bootstrap MFT frammentato, DATA resident in ATTRIBUTE_LIST nel record base/estensione, discovery dimensioni e cleanup owned; controlli stale-base/short-read/OOM.
- Fixture reali del parser: FILE 8 KiB/USA, resident 6.000 byte, MFT extents/LZNT1 e liste resident; host normali/sanitizzati PASS.
- Stream nominati e ulteriori combinazioni di liste/stream non vengono dichiarati implementati.

## Regressione integrata immagini: 108 controlli PASS, prestazioni aperte

Ricevuta: `expanded-final-result.json`. Tutti i 108 controlli del guest corrente PASS: Apple avanzato implementato, codec, AppleSingle/MacBinary/segmenti/NDIF, annidamento e inventario finale vuoto.

SHA backing prima/dopo invariato: `b49b84696de9e1ef60a2a132bdf5bdad7a97ed16168e0f9846a951194a30becf`.

**Fallimento originario conservato:** timeout ADC con budget 45 s, senza prova sufficiente di deadlock. ADC isolato poi PASS (attach 30,579 s); ripetizione integrata con budget 180 s PASS. Nella ripetizione ADC 87,238 s e zlib 162,235 s. Non è una correzione delle prestazioni e non chiude l'accettazione latenza/seek/revalidazione. La ricevuta fallita e lo screenshot originale sono conservati.

## Matrice host: provenienza e retest espliciti

Prima esecuzione: 52 suite, **48 PASS / 4 FAIL**, ricevute originali intatte in `host-matrix.tar.gz`.

- Foundation: aspettative storiche ABI/contratto estese con fixture M8 separata e mutation rejection; baseline M6/M7 originali conservate. Retest PASS.
- FS2 import: host ext4 rifiuta sparse file esattamente 16 TiB (EFBIG); fixture a 16 TiB meno 16 KiB. Permesso il reale indice sparso bounded da 256 KiB, senza falsamente sostenere che ogni allocazione sia una pagina. Normal/sanitized PASS, inclusi rollback e 16 fault write/flush/torn.
- Lifetime: mancava l'argomento fixture nell'orchestratore; retest con argomento corretto UBSan-stack/ASan PASS.
- `legacy-input`: harness obsoleto che richiede sorgenti facade deliberatamente ritirati. **Non PASS e non ricreato**; escluso dall'elenco corrente. Canonical usbcore/usbhid/input-routing e retirement hanno gate propri eseguiti.
- Aggiunta la suite LZBITMAP al runner corrente: elenco attivo 52 suite. `host-consolidated.json` riporta 52 PASS **con retest**, non una prima esecuzione pulita.

Il runner corretto `tests/test-m8-implemented.sh` richiede le fixture manager esplicitamente; accetta il corpus esterno via `TMC_LZBITMAP_CORPUS`. Nuova esecuzione completa e gate guest aggiuntivi sono in corso; il loro esito va aggiunto soltanto dopo conclusione verificata.

## Gate ancora aperti

1. Esito della nuova matrice host unica e immutabilità sorgenti.
2. Ripetizione sulla ISO corrente di namespace, grafica/Spotlight/Mission Control/mount, Recovery e installato 512/4Kn.
3. Copertura completa dei filesystem USB (non deducibile dai soli test FAT32), fonti immagini su NTFS, fault/concorrenza/sessione estesi e grafica/performance.
4. Varianti funzionali elencate come non implementate sopra; corpus indipendente più ampio.
5. Accettazione su hardware fisico separata. Nessun massimo IRQ-off fisico o supporto USB 3.1 reale certificato.

Il test finale di **tutto quanto implementato M8** non è ancora dichiarato concluso. Le varianti non implementate restano nel perimetro richiesto, non vengono cancellate per ottenere una chiusura nominale.

## Aggiornamento — nuova matrice unica conclusa e gate guest estesi

### Host: 52/52 PASS in una singola esecuzione corretta

Il runner corretto è ora effettivamente terminato **exit 0**, 52 suite, zero failure, `SOURCE_CHANGES []` (2.713,452 s complessivi). Ricevute: `host-corrected-results.json` e `host-matrix-corrected.tar.gz`. Questo nuovo risultato non modifica il precedente 48/4 né il consolidamento con retest, conservati separatamente. Tutti i 1.029 fingerprint produzione/tool/vendor sono ancora identici.

### Guest correnti conclusi PASS

- Namespace: otto comandi con percorsi/nomi lunghi, apertura DMG da backing FAT, pin/remount/detach e backing invariato.
- Spotlight proporzionale, scorciatoie verticali, Mission Control/ottica Dock e tema/sfondo: quattro harness grafici PASS, più mount/unmount Terminale/Finder/toolbar Utility Disco PASS. Ricevute nella prima matrice guest aggiuntiva.
- Installazione GUI **512 byte e 4Kn**: entrambi i gate completi PASS. Target mai formattato dall'host; import dell'account/documenti dal live, boot UEFI senza ISO, scritture/snapshot/restore, Recovery interna con reinstallazione e SHA dell'intera partizione dati invariato, riavvio finale e documenti/snapshot ancora leggibili. Nel gate 512 verificata anche promozione OpenCore in NVRAM prima del primo boot nativo. Non sono prove hardware.
- USB filesystem: **8/8 PASS**, NTFS, exFAT, TMCFS2-512 e TMCFS2-4Kn su **entrambi xHCI ed EHCI**. Lettura originaria, scrittura reale, umount/mount, rilettura persistente, shutdown e hash dell'originale fixture invariato. I TMCFS2 sono copie dichiarate dei target installati via GUI, non filesystem creati dall'host. In entrambi i casi NTFS: verify/attach/lettura/detach DMG, rifiuto umount del backing pinnato, inventario finale vuoto. Questi otto PASS sono distinti dagli otto guest USB fault/storage del checkpoint iniziale.
- Drag grafico: 24 report reali, geometria pixel esatta e nessuna traccia al ritorno; campioni 0,0695–0,1376 s. Animazioni PASS con endpoint geometrici esatti, tre cicli Mission Control e libreria, contabilità CPU read-only e drag. Sono misure locali QEMU, non fluidità/GPU hardware certificata né confronto prima/dopo sufficiente a chiudere performance.

### Fallimenti e adattamenti harness: non nascosti

Prima matrice guest aggiuntiva: 5 PASS / 3 FAIL. I due installer fallivano sulla scorciatoia F2 ritirata; Recovery usava l'atlante cursore pre-M7. Successivi tentativi e ricevute restano tutti archiviati.

Gli adattamenti sono esterni e dichiarati in `run-current-harness.py`/ricevute harness, senza modificare produzione, guest memory o azioni app: apertura app con autentico Spotlight; tasti Command/Option correnti invece delle vecchie equivalenze Ctrl; cursore confrontato con RGBA/hotspot di `Normal.cur` mediante il gate M7 esistente, non più con lo sprite fallback; fixture stress con l'account realmente iscritto `Fs2Install`, anziché `User`. Le versioni eseguite e le diff sono registrate. Per Recovery il messaggio attuale dice «Per una nuova installazione, avvia dal supporto di installazione.»; non corrisponde più alla vecchia stringa attesa. Il controllo cursore corrente è già PASS, quello dell'intero flusso senza installazione è in retest.

La prima regressione Finder trasferimenti ha passato cinque gruppi reali prima di fermarsi sulla copia-drag con Ctrl obsoleto; Utility Disco ha superato paginazione/wheel prima di usare Ctrl-W obsoleto. Lo stress backup si è fermato al preflight host cercando `Users/User`, non ha provato il backup. Sono fallimenti della rispettiva esecuzione, non PASS globali. Retest con contratti UI/fixture correnti in corso.

**Export exFAT guest resta FAIL aperto:** completati RW FAT32/NTFS/exFAT, copie bidirezionali da 65.537 byte, catena move e Cut/Paste/drag Finder cross-filesystem. La conferma `diskutil exportExFAT ... --confirm` non ha mostrato il completamento entro **240 s**; nessuna prova sufficiente per chiamarlo solo lentezza o deadlock. Non conclusi export partizione/snapshot e relativi fsck finali. Il percorso attuale azzera e verifica il gap settore per settore con flush: candidato da misurare, non diagnosi dimostrata né correzione eseguita.

### Conservazione

Nuove ricevute/log/scripts: `current-final-guests.tar.gz`, JSON sintetici adiacenti e manifest aggiornato. Le grandi immagini guest e l'ISO restano solo esterne. Le schermate integrate iniziali sono conservate come WebP lossless con hash RGBA identico, inclusa quella del timeout; gli hash dei PNG originari sono nelle ricevute encoding. Workspace verificato sotto **128.000.000 byte**.

**M8 non concluso:** oltre alle varianti funzionali ancora non implementate e all'hardware fisico, rimangono il gate export, gli ultimi retest UI/backup e l'accettazione prestazionale. Nessun commit/push/bump/release.

## Esito finale di questa esecuzione — nessun processo di test lasciato in corso

- **Recovery ottica senza installazione PASS**, con cursore attuale Normal.cur/hotspot, guida reale del nuovo installer, destinazione non selezionabile e fingerprint GPT/boundary invariati. Le tre precedenti aspettative stale (sprite, geometria alternativa, testo) sono conservate come tentativi falliti.
- **Trasferimenti Finder completi PASS** dopo aggiornamento ai veri Command/Option: copia/taglia/incolla, drag tra cartelle/sidebar/desktop/Terminale, collisioni senza sovrascrittura, clipboard/session lock e cold reboot con verifica dati. Alcuni messaggi del vecchio harness citano ancora Ctrl: fa fede la mappatura di input registrata, non quell'etichetta storica.
- **Catalogo Utility Disco completo PASS su fixture isolata**: 43 snapshot, pagine via wheel/tastiera, verifica oltre l'ottavo slot, apertura snapshot e checkpoint locale realmente RO in Finder, originale frozen contro marker live diverso. Navigazione Snapshot mediante il testo visibile e scroll autentico, non il vecchio offset fisso che ora puntava a Libreria. La copia isolata proviene dal target GUI-installato, con piccolo file roundtrip USB aggiuntivo dichiarato; nessun format dell'host.
- **Backup/ripristino Recovery 4Kn PASS con un gate specifico corrente**: clone isolato del target installato, fixture stress dichiarata (1.100 file e 20 snapshot), hash esatto del documento 128 KiB e snapshot leggibili; creazione backup da Recovery interna, modifica persistente del marker dal sistema installato, ripristino da Recovery, cold reboot e marker originale recuperato, hash del documento immutato, snapshot preesistente e volume completo verificati. Ricevuta `isolated-backup-qa/backup-core-result.json` nell'archivio: non attribuire questo PASS all'intero vecchio harness UI/backup.

**Harness UI/backup esteso ancora non PASS.** Prima il riuso del disco modificato dal catalogo aveva prodotto il marker legittimo `AFTER_CATALOGUE` anziché l'aspettativa originale: test separati su clone per evitare contaminazione. Sul clone 4Kn il file e lo snapshot corretti sono stati letti, ma il vecchio harness si ferma aspettando la scheda «Salva documento» che il chooser corrente non usa più (mostra «Salva» / «Salva col nome:» e geometria diversa). Non è stata abbassata l'asserzione per dichiararlo passato: la prova guest di salvataggio attraverso il chooser/paginazione estesa resta da aggiornare e concludere. I gate host filepanel/namespace/paginazione sono PASS, ma non sostituiscono questo gate guest.

**Stato M8 al termine:** regressione host corretta 52/52, guest immagini 108 controlli, 16 prove USB distinte, namespace/grafica/mount/animazioni, installazione-Recovery 512/4Kn, Recovery senza installazione, trasferimenti Finder, catalogo snapshot e backup Recovery 4Kn superati nei perimetri descritti. **Non tutto il finale M8 è PASS:** export exFAT guest in timeout, chooser/paginazione guest residui e performance/corpus/varianti funzionali già elencati restano aperti. Hardware fisico sempre separato. Nessun commit/push/bump/release/upload.

Prossimo nodo operativo: diagnosi misurata dell'export (non aumentare soltanto il budget per chiamarlo risolto), aggiornamento del gate chooser alla UI corrente e relativo roundtrip, poi riesecuzione dei gate influenzati da eventuali modifiche di produzione. Le varianti Apple/container/NTFS non implementate non sono cancellate dal perimetro.
