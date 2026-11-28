> **Aggiornamento APFS corrente:** vedere [M8-APFS-AVANZATO.md](M8-APFS-AVANZATO.md). La precedente matrice host è stata interrotta su richiesta dopo 5 PASS; non è una matrice completa. La nuova implementazione APFS invalida l’applicabilità dei PASS guest HFS alla nuova ISO. Il prossimo turno parte con la matrice fresca da zero, senza ereditare questi PASS. Fusion e gli altri residui espliciti rimangono aperti.

# M8 — commit richiesto e implementazione HFS avanzata

**Checkpoint creato e pushato:** `4019a298f374ce7d8bea5e663e38a7fb54ddceac`, parent `503ce8e3…`, albero `39e8298222edf1c37432ec9be21697cf24eb17eb`. Main remoto riletto, push fast-forward, clone remoto indipendente e `git fsck --full` PASS. Ricevuta `evidence-m8-hfs-journal-alias/checkpoint-4019a29-push.json`. Esclusi upload personali, credenziali, dischi di prova e media Apple. Nessun nuovo bundle pesante locale.

Le seguenti modifiche HFS sono successive a quel commit e sono ora nel **secondo commit `01012d569fd9a10d5d3c4b0a7ee586100904cd1c`**, pushato fast-forward su main: fetch remoto indipendente, commit/albero identici e fsck PASS. Ricevuta `private-backup/git-history/m8-01012d5-push.json`. **Non sono una dichiarazione di completamento M8 o una release10.3.** Test e manifest compatti: [evidence-m8-hfs-journal-alias/manifest.json](evidence-m8-hfs-journal-alias/manifest.json); matrice61gate corrente `test-matrix-hfs-current.json`.

## APPLE-06 — journal HFS+ realmente letto, non solo rifiutato

Integrazione di produzione in `storage/hfs.c` e nuovo `storage/hfs_journal_ro.h`:

- Journal interno JNLx, header/campi controllati in entrambi gli endian; unità del journal512/4096, range circolare committed `[start,end)`, header/checksum, block list e checksum dati quando dichiarati.
- Letture attraverso overlay posizionale read-only, inclusa la volume header: metadata journalizzati sono visibili al vero catalogo/extents/attribute/data reader. Sorgente mai scritta e nessun callback write necessario.
- Descrittori di extent, non copia del volume o dei payload: sovrapposizioni parziali/complete applicate in ordine cronologico, wrap, blocchi killed, più transazioni e continuazioni dello stesso sequence number. Overlay ricreato per operazione pubblica, senza cache persistente stale; il costo di questo replay per operazione non è ancora un benchmark prestazionale.
- Transazioni incomplete, progressione nulla, checksum corrotti anche su una vecchia mappatura poi sovrascritta, sequenze errate, destinazioni fuori volume/sul journal/JIB, flag sconosciuti, journal esterno/need-init rifiutati. Nessun replay distruttivo o prefix guessing.

**Test host PASS:**31fixture strutturali,88casi espliciti O1/O2 ASan+UBSan. Per ogni positivo l'intero volume letto dal prodotto è confrontato byte per byte con un replay oracle Python indipendente, poi test pubblici stat/list/read, Unicode/decmpfs/symlink già esistenti. Sweep OOM e tutti i boundary I/O dell'apertura, zero memoria owned e SHA256 integrale di ogni sorgente invariato. Le fixture non sono un corpus di journal dirty estratto da macOS: tale interoperabilità autentica resta aperta.

## APPLE-07 — Finder AliasRecord v2, non file vuoti fittizi

Nuovo `storage/hfs_alias_ro.h`, usato dal resolver HFS+ di produzione:

- Parser Resource Manager con header/data/map/type/reference/name bounds, resource `alis` ID0 univoca e AliasRecord v2 a dimensione esatta.
- Risoluzione reale per CNID e data creazione del target; identità volume tramite firma/data creazione/nome, incluso nome Unicode UTF-16 nel tag15. Un vecchio nome target non impedisce di seguire il CNID dopo rename.
- File/cartelle, catene e target symlink; controllo ancestry per impedire l'accesso diretto ai cataloghi privati hardlink, limite condiviso di40espansioni per cicli. Nessuna apertura di percorsi host, rete, volumi esterni o disk-image alias ricorsivi.
- Volume/target stale, tipo errato, dangling, cicli, record/resource-map malformati falliscono esplicitamente. Non viene restituito un documento vuoto perché il data fork dell'alias è vuoto.

**Test host PASS:**34casi O1/O2 ASan+UBSan su17fixture, cinque percorsi con confronto integrale dei70.123byte, EOF/cross64KiB, lista via alias cartella; OOM e38boundary I/O per la catena, zero leak e sorgenti invariate. Gli otto record v2 canonici sono decodificati anche da **mac_alias2.2.3**, senza importare il parser di prodotto nel generatore. Il riferimento indipendente decodifica i record, non certifica il filesystem completo.

**Limiti espliciti:**solo HFS+ AliasRecord v2/resourceID0 nei casi provati; AliasRecord v3, bookmark moderni, varianti classiche HFS/HFSX non provate e alias esterni/rete/disk-image non chiusi. Non è una ricerca euristica per nome che può aprire un file diverso.

## Artefatto corrente, regressioni e guest

ISO sperimentale10.2.6 SHA256 **`b9eeea68270e78d85245a98146e48ffd05513692b83dc792f0f355bfdfd718ec`**, KernelCache `26415df36f600e4567c8a7f65b2d7ed54beb2d54ed002d1c2304ba309128e439`; build exit0,118warning (nessuna nuova diagnostica HFS nel build finale). Input/HID e562pin storici invariati, sei estensioni storage già revisionate preservate.

Nuove suite `test-hfs-journal.sh` e `test-hfs-alias.sh` aggiunte al runner di regressione implementata: ora55suite, non una matrice finale di funzioni mancanti. Test mirati journal/alias/M0 PASS sull'albero finale; Apple volumes/RO features, namespace-wide, image checksums, foundation PASS prima della sola inizializzazione difensiva di due variabili locali che ha rimosso una diagnostica `maybe-uninitialized`. Nuovo build dopo tale correzione.

Il primo build `8033bbe0…` e il primo guest sono stati ritirati esplicitamente per eliminare quella diagnostica prima del gate finale; la ricevuta di interruzione è conservata, nessun PASS guest attribuito a tale tentativo. Un M0 intermedio ha correttamente segnalato inventario UI stale dopo l'edit: rivisto il delta (unico nuovo literal `alis`, identificatore di formato), aggiornato solo l'inventario derivato, M0 finale PASS. Nessun refresh di pin storici.

**Guest live PASS**, exit0,509,785s, e **Recovery ottica PASS**, exit0,581,563s:30comandi per modalità sulla stessa ISO finale, SHA256 integrale del backing invariato in entrambi i casi. Esecuzioni sequenziali tramite USB/input nativi e Terminale pubblico; fingerprint di tutti i sorgenti del gate invariato prima/dopo (`source-changes-hfs.json=[]`). Quattro immagini positive: journal LE512wrapped, BE4096wrapped, overlap parziale e alias; lettura/hash integrale target, backing busy refusal e detach. Tre negativi journal devono rifiutare attach e lasciare registry vuoto. Esiti definitivi nelle ricevute, non ereditati dal PASS host.

**Regressione DMG Apple originali PASS**, exit0,17,933s:SFMono/NY originali SHA pinned, quattro casi UBSan-stack/ASan-memory, interi pacchetti confrontati con7zip indipendente. È una regressione sul corpus autentico ordinario, non un corpus autentico di journal dirty/alias.

**Nuova matrice host55suite avviata**, dopo i due guest e il corpus Apple, senza altro guest concorrente. Il risultato completo non è ancora noto: vedere `current-status.json` e le ricevute `full-host/` quando presenti. Non chiamarla PASS prima dell'exit finale e del confronto sorgenti. Gli originali Apple restano esterni e non vengono ridistribuiti.

## Rimane aperto

APFS sealed/hashed-fext, Fusion multi-store, snapshot Apple reali, firmlink; corpus autentico dirty-journal/alias e varianti HFS sopra elencate; varianti container/NTFS e UI residue, nuova accettazione installato/Recovery interna/trasporti/settori della ISO corrente e misure fisiche distinte. Il precedente A/B TCG e i PASS UI/installazione riguardano la ISO `e53f9059…`, non sono trasferiti implicitamente alla nuova. Nessuna certificazione hardware, video finale/upload Drive o release10.3.
