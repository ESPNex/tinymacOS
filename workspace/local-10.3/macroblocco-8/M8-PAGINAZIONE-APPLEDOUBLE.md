# M8 — paginazione di produzione, TCG A/B e AppleDouble

**Avanzamento parziale, non accettazione completa M8 né release 10.3.** Checkpoint remoto verificato `503ce8e3…`; modifiche successive non committate/non pushate. Input/HID e pin storici non modificati. Evidenze compatte senza screenshot/dischi: [evidence-m8-pagination-appledouble/manifest.json](evidence-m8-pagination-appledouble/manifest.json).

## Paginazione integrata in produzione

`include/tmcbfs2.h`, `storage/tmcbfs2.c`, `fs/tmcbfs2_runtime.c`: visita batch limitata alla pagina, non ricostruzione per-entry del prefisso. Test differenziale reale live/snapshot con ordine/skip/cap/EOF, overlay root/System, errori I/O e OOM, senza cache persistente stale. Suite normale e sanitizer PASS.

Pagina avanzata 13, stessi risultati:

| Vista | Letture precedenti | Letture nuove | Riduzione |
|---|---:|---:|---:|
| Live | 4.407 | 24 | 183,6× |
| Snapshot | 5.509 | 34 | 162,0× |

Questi sono contatori di blocchi host, non secondi o stime hardware. Aggiunti anche contatori dell'allocator payload nel backend di test: chiamate live4407→24 e snapshot5509→34; **picco aggiuntivo invariato32.960byte**, zero residui in entrambe le modalità. Non è un risparmio di picco, ma di chiamate/riletture; esclusi overhead libc, array d'output, stack e heap guest. Normale e ASan+UBSan emettono entrambi il marker finale dopo `close/free` e assert zero-owned. I wrapper dei due tentativi con contatori hanno raggiunto il timeout del tool (30s e180s), mentre i processi hanno continuato fino ai marker completi: non inventato un exit0 non raccolto. Dettagli `allocation-counter-check.json` e `pagination-runtime-exit.json`; i precedenti test senza questi contatori avevano exit0 raccolto.

## Confronto guest TCG concluso PASS

Ricevuta: `tcg-comparison.json`, risultati grezzi `baseline-tcg.json` e `optimized-tcg.json`. QEMU q35/TCG/CPU max/SMP2/512MiB/NVMe/tablet USB nativo, stesso framebuffer. Albero baseline isolato, **esattamente tre file di produzione diversi**, quelli della paginazione; niente rollback nell'albero utente. Entrambe le ISO realmente installate dalla GUI, poi stress aggiunto offline e dichiarato: 1.100 file + documento128KiB +20snapshot. Non è una prova di creazione massiva guest.

Controllo indipendente read-only dei due dischi spenti: **1.101 file**, identità nomi/tipi/dimensioni/contenuto completo SHA256 `a3b639ac07bf32448ec496eb89002f82a08f47a58ea0695ef58fc041f66c213f`. Entrambi i benchmark verificano SHA del documento e shutdown.

| Cinque campioni pagina17→18 | Mediana prima | Mediana dopo | Rapporto | Max/p95 empirico dopo |
|---|---:|---:|---:|---:|
| Finder | 24,1950s | 0,3289s | 73,56× | 0,3300s |
| Chooser | 23,6158s | 0,3407s | 69,32× | 0,3445s |

Prima traversata, somma delle17transizioni: Finder445,4968→7,1520s; chooser451,9008→6,8806s. La sola pagina misurata rispetta l'obiettivo TCG p95<=2s; non rende PASS tutto PERF-03.

**Limiti:** ordine ottimizzata→baseline, sequenziale e non randomizzato; nessuna compilazione o altro guest durante i tempi. Tempo host monotonic click→bitmap esatta, include QMP/screendump/matcher, esclude digitazione. Con n=5 il p95 nearest-rank coincide con il massimo, non è una stima robusta della coda. Non sono FPS, durata IRQ-off, input latency pura o velocità fisica. Non si applica un fattore arbitrario TCG→hardware.

Il primo tentativo ottimizzato fallì solo nel controllo SHA scritto dal test (aspettativa errata sul delimitatore del fixture), non per corruzione dati; ricevuta conservata e non mescolata alle serie finali. Due precedenti tentativi installer usavano scorciatoie obsolete: fallimenti conservati, driver aggiornato ad avvio pubblico via Spotlight/Terminale, nessuna modifica input del prodotto.

## AppleDouble e lifetime

Pairing esplicito `._nome` v1/v2 con file dati `nome`, due sorgenti pinned e stream sintetico AppleSingle con fork presi in prestito; nessuna ricerca implicita non protetta. Manager **122 casi PASS** normale/sanitizer: stored/ADC, versioni/entry duplicate/data-entry/bounds/overlap/resource-map/companion mancante, rollback/OOM.

Lifetime con backend FS2 reale, normale+ASan PASS: writer già aperto rifiuta attach, entrambi gli inode protetti da write/remove; rename del companion mantiene lettura esatta del file ISO; OOM rilascia entrambi, detach permette rimozione. Non è una prova IRQ/concorrenza/hardware. NDIF senza checksum resta esplicitamente non verificato (`-2`), non autenticato.

Gate guest live e Recovery ottica e gate completo UI/backup avviati sequenzialmente dopo il benchmark: vedere gli esiti aggiornati sotto; non ereditano il PASS host. Fixture AppleDouble costruite dal test, non corpus Apple storico autentico.

## Artefatto e regressioni

ISO sperimentale ancora10.2.6: SHA256 `e53f905944444cadb500508ffd65b0ddd6c5e657b9fc29aa86c302e2369a7e7c`; kernel `d99193ef2cf75602ae42c6b6a9ec2c1a8b040338fa1216632bce29de4289d021`. Baseline A/B ISO `b355c1ea7ef95531500b80cc8e3b867226f0472d9ba2c56c20d3193e08a5696f`.

Installazione GUI corrente **5 controlli PASS**: vero format/import TMCBFS2, priorità OpenCore in NVRAM con ordine precedente preservato, boot NVMe senza ISO/account/file/CoW restore, reinstallazione Recovery interna con SHA integrale della partizione dati invariato, riavvio e documenti/snapshot nuovamente usabili. Anche la baseline ha superato separatamente questi cinque controlli. Non copre tutti i trasporti o4Kn.

Sette regressioni mirate PASS: namespace-wide, apple-ro-features, apple-volumes, image8-checksums, ntfs-streams-independent, fs-gate, filepanel. M0 PASS562pin storici +6estensioni già revisionate. Fingerprint di produzione ricontrollato identico a quello della build. Non è la nuova regressione completa53suite o la matrice finale.

## Esiti guest correnti

**AppleDouble live PASS** exit0,223,199s; **Recovery ottica PASS** exit0,199,134s:34comandi ciascuno, quattro positivi v1/v2 stored/ADC con attach/lettura contenuto ISO/unmount del backing rifiutato/verify onesto/detach, sette negativi con assenza di device residui; SHA256 dell'intero backing invariato prima/dopo. Le ricevute `appledouble-live-result.json` e `appledouble-recovery-result.json` riportano comandi e tempi reali sulla ISO `e53f9059…`. Non coprono installato/Recovery interna, trasporti USB o corpus autentico storico.

**Gate completo scalabile UI/backup PASS**, exit0,237,881s, sei controlli nella stessa esecuzione pulita:

1. TextEdit apre/salva128KiB attraverso il chooser moderno, readback SHA integrale esatto.
2. Finder raggiunge file1099 con vere syscall e pagine limitate.
3. Time Machine raggiunge/verifica snapshot20 nella terza pagina.
4. Chooser TextEdit raggiunge/apre file1099.
5. Recovery interna crea il backup locale shared-root CoW.
6. Modifica marker, ripristino Recovery, coldboot: account/marker precedente/file128KiB ripristinati e snapshot preesistenti ancora validi.

Ricevuta `ui-fs2-backup-ui-result.json`. Il vecchio fallimento resta storico e conservato; non è stato trasformato retroattivamente in PASS. Driver aggiornato alle scorciatoie moderne e all'account reale, attesa bitmap ad ogni pagina: nessuna modifica HID/input.

**Gate chooser separato fresh+coldboot PASS**, `ui-filepanel-roundtrip-result.json`: nome completo `m8-chooser-proof.txt` osservato nel vero dialogo/documento e SHA fresco in Terminale pulito, poi spegnimento/riavvio e SHA nuovamente identico. Questi PASS chiudono i due percorsi specifici precedentemente falliti/aperti, non tutti i trasferimenti/cataloghi/collisioni/lock richiesti da UI-05 o la matrice completa M8.

## Residui vincolanti

APFS sealed/Fusion/snapshot/firmlink, journal HFS/alias e relativo corpus indipendente; varianti container/NTFS residue; ulteriori trasferimenti/cataloghi/collisioni/lock UI e matrice61gate; reattività grafica/IRQ e hardware fisico distinto. Un rifiuto sicuro non equivale al supporto. Nessun video finale, upload Drive o release10.3 finché non è soddisfatta l'accettazione richiesta. Piano aggiornato: [PIANO-TEST-COMPLETO-10.3.md](PIANO-TEST-COMPLETO-10.3.md), protocollo TCG §5.1.
