> **Checkpoint storico per USB:** il seguito software e le nuove prove USB sono in [M8.3b.6](M83B6-USB-EXECUTOR-INTEGRATO.md). I risultati namespace e gli hash ISO qui sotto restano quelli di questo checkpoint, non prove della nuova build USB.

# M8.3b — namespace condiviso, percorsi lunghi e regressione integrata

**Stato: implementazione aggiuntiva concreta, non completamento dell’intero perimetro M8 richiesto.** Questo checkpoint sostituisce il precedente solo per lo stato dei sorgenti correnti; non trasforma i gate storici in prove della nuova ABI. M8.3b e M8.4 rimangono aperti.

## Implementazione eseguita

- ABI kernel/userspace: `PATHLEN` da 144 a **2048 byte**, `Dirent.name` da 48 a **1021 byte**. Limiti utili: 2047 byte per percorso e 1020 byte per componente UTF-8; non un numero garantito di caratteri Unicode per ogni filesystem. `sizeof(Dirent)=1056`, `sizeof(Event)=2080`.
- Normalizzazione e join utenti/kernel coerenti, inclusa la lunghezza normalizzata massima esatta. Nessuna accettazione mediante troncamento del componente al vecchio limite.
- Rimossi anche i limiti indipendenti di 1020 byte sul percorso completo degli adapter **FAT32/exFAT e NTFS**. Per NTFS `stat`, che prima restituiva il nome vuoto, il confine comune ora conserva la grafia del componente richiesto; non promette una diversa canonicalizzazione del nome su disco.
- Finder: campi nuovi nomi/rinomina, copia e collisioni; pannelli e clipboard file; Terminale con input capace di contenere percorsi quotati oltre i precedenti 320 byte. Le strutture condivise per eventi, FD, sorgenti immagini e richieste vengono ricompilate con la stessa ABI.
- Stack: copia utenti con DFS **iterativa** e pagine da 16 elementi fuori stack; cancellazione nativa con DFS su heap e passaggio di validazione prima della mutazione; frame ricorsivi delle copie cross-volume e delle cancellazioni foreign spostati su heap. Conservati i limiti di profondità preesistenti dei rispettivi motori di copia/foreign, non dichiarati illimitati.
- Le grandi liste di Spotlight/anteprima/inizializzazione kext non sono più allocate sullo stack. Il `Process` temporaneo del lettore kext è ora heap-owned con cleanup su OOM, open/stat/read e letture parziali. L’audit ha trovato un frame da **96.384 byte** dopo l’allargamento: corretto a **1.104 byte**, non aggirato aumentando soltanto lo stack.
- Stack kernel per task: 64 KiB. Il più grande frame individuale nell’audit delle 13 unità coinvolte è 14.928 byte (`fs2_list`); **non** è una misura del massimo call-chain/IRQ né un watermark runtime.
- APFS: nomi reali dei volumi fino al campo APSB da 256 byte, anziché fallback per ogni nome oltre 47 byte. Alias stabili `Volume N` mantenuti; duplicati/nomi riservati restano disambiguati. Fixture positiva con etichetta UTF-8 da 240 byte.

### Compatibilità da non confondere con supporto universale

L’ABI interna è cambiata: **kernel e applicazioni devono provenire dalla medesima ricompilazione**. Il numero di revisione nel sorgente non è un protocollo runtime di negoziazione con vecchi eseguibili. Non è autorizzato installare il solo kernel sopra app vecchie.

I formati persistenti nativi **TMCBFS2/TMVOL2 e DesktopLayout non sono stati allargati**: il loro limite di nomi nativi da 47 byte rimane. La nuova ABI consente di indirizzare/esporre nomi foreign lunghi; non certifica la creazione di nomi lunghi nel formato nativo. La matrice installato/upgrade/Recovery non è chiusa.

## Prove sui sorgenti correnti

| Gate | Risultato e significato |
|---|---|
| Build completa app, kernel, Recovery, EFI e ISO | PASS; 118 warning, non zero-warning né release |
| Confini ABI reali O1/O2 ASan+UBSan | PASS: 1020 byte UTF-8, percorso esatto 2047 byte, overflow rifiutato, join relativo e normalizzazione |
| `readall` kext reale O1/O2 ASan+UBSan | PASS: entrambe le allocazioni, errori open/stat/read, ogni lettura corta, cleanup FD/heap |
| Adapter montati FAT32/NTFS/exFAT, normale e ASan+UBSan | PASS: componenti UTF-8 da 240 byte, percorsi da **1708 byte**, create/stat/list/open/write/read/rename/rimozione ricorsiva senza troncamento; fsck indipendenti e regressione export |
| Lettori Apple O1/O2 ASan+UBSan | PASS: 18 esecuzioni, inclusa etichetta APFS lunga, alias precedente, letture/case/normalizzazione/compressione ordinaria e cleanup. Le fixture negative non contano come supporto |
| Contenitori/codec host | PASS: 56 casi nelle due modalità, 42 fault segmenti compresi nel gate; UDIF, segmenti, NDIF raw/zero/ADC, cinque codec e lifetime. Non tutte le varianti di formato |
| Lifetime sorgenti FS2/immagini | PASS nelle due modalità (stack reale UBSan e memoria ASan); pin, snapshot, rollback OOM e cleanup |
| Reader NTFS avanzato | PASS O1/O2 ASan+UBSan: record FILE 8 KiB/USA, resident >4 KiB, DATA ATTRIBUTE_LIST, LZNT1, sparse/initialized tail e fault. Bootstrap MFT e corpus residui ancora aperti |
| Driver/gate host e protocollo USB BOT | PASS sui sorgenti correnti; modelli espliciti, non hardware fisico né chiusura USB IRQ-off |
| FS2 runtime e trasferimenti completi | **PASS normale e ASan+UBSan**, inclusi 200 livelli nativi reali, albero da 1100 file, copia iterativa a 24 livelli, 32 interruzioni write con cleanup, cold remount/checksum, clipboard 2047 byte, paginazione Finder/Time Machine e pannelli. Script completo rieseguito con exit 0 dopo la correzione della sola fixture sidebar |
| Guest UP namespace lungo | **PASS, 8 comandi**: input da 333 byte, `cat`, verify/attach DMG tramite percorso oltre il vecchio limite, lettura del file interno, pin della sorgente, detach e inventario vuoto. SHA backing invariata |
| Guest UP NVMe timeout | PASS: Spotlight durante attesa DMA **0,568 s**; ritorno timeout osservato **32,497 s**; nessuna immagine pubblicata, Terminale utilizzabile e backing invariato |
| Guest UP AHCI timeout | PASS: Spotlight durante attesa DMA **0,501 s**; ritorno timeout osservato **44,470 s**; nessuna immagine pubblicata, Terminale utilizzabile e backing invariato |
| Guest SMP contenitori/Apple/codec | **PASS, 66 comandi e 2 vCPU**: cinque codec, HFS/APFS ordinari, tre layout segmentati UDIF, due NDIF, annidamento, pin, rollback corruzione, hash e detach; backing invariato. Ricevuta completa distinta dal primo tentativo interrotto |
| Guest UP 129 MiB, contesa e Ctrl-C | **PASS, 12 controlli** sulla nuova ISO: UI durante verify/attach, kill differito, secondo Terminale in contesa, hash del file da 129 MiB, detach e backing invariato; 3156 switch gate / 416 attese / 16628 concessioni finali |
| M0 e vincoli input | PASS: 563 hash bloccati + 5 estensioni bulk esplicite storiche; handler HID/input e baseline originali invariati; inventario 183 file / 2681 letterali |

Le misure guest sono intervalli host Enter/shortcut→pixel, con TCG e carico concorrente. Il tempo AHCI di questa esecuzione **non va sostituito con i circa 31 s del vecchio checkpoint**. Non misura IRQ-off massimo, latenza fisica dell’input o deadline wall-clock certificata su hardware.

## Identità dell’artefatto corrente

- ISO: `dbbbe7c14c947428932756c719fffd88de5419752aea792477e38140eaf9078e`
- Debug kernel: `761fa4b5bb2d35040ee22005d6432cc5eea744fcc5234ed51ca631e36b375b1d`
- Build/media grandi soltanto in `/var/tmp/tmc-perimetro/build/`; nessun caricamento/rilascio. Questi percorsi scratch non sono un backup persistente.
- Evidenze persistenti: `evidence-m83-namespace/` con manifest, 62 fingerprint sorgenti e archivio compatto. I genitori pre-edit di 18 file produzione sono catturati con hash e patch; **solo 2** coincidono anche con file presenti nel manifest del checkpoint precedente. Non chiamare tutta la patch “parent-verified” contro Git.

## Tentativi interrotti e limiti delle prove

Un primo guest SMP è terminato con QMP BrokenPipe dopo 15 comandi; processo QEMU non più vivo durante pressione di memoria del workspace (host circa 2 GiB). Conservata ricevuta **INTERRUPTED**, non un PASS e non prova conclusiva della causa. Un precedente host ASan è stato terminato e un tentativo con `stdbuf` aveva preload incompatibile con ASan: entrambi scartati. I test FS2/trasferimenti sono rieseguiti senza `stdbuf`, con leak/error detection attiva e quarantena ASan da 16 MiB per contenere le risorse. Nessun cambiamento prodotto è stato giustificato dichiarando questi tentativi riusciti.

Il gate trasferimenti ha inoltre trovato una vecchia aspettativa del test sidebar: pretendeva cliccabile una riga fuori da una finestra alta 392 px. Fallimento riprodotto anche usando il Finder pre-edit (`sidebar-fixture-baseline.json`). Corretta soltanto la fixture: verifica ora la riga ritagliata a 392 px, la riga visibile a 430 px e il ritaglio a 300 px. Produzione sidebar non modificata; browser/pannelli normali e ASan+UBSan rieseguiti con esito PASS.

## Perimetro ancora bloccante, non spostato né cancellato

- **USB fisico:** lock lungo IRQ-off, serializzazione core/HCD/lifetime, hot-unplug e fault concorrenti; stress IRQ-off misurato su hardware. Non modificati HID/input né rimosse guardie per far apparire il supporto.
- **Apple avanzato:** APFS sealed/Fusion/checkpoint-tree/snapshot/firmlink; HFS journal sporco/directory hardlink/alias; LZBITMAP e corpus reali. L’etichetta APFS lunga non risolve queste funzioni.
- **Contenitori:** ulteriori segmentazioni/descrittori distribuiti e naming arbitrario; NDIF fuori MacBinary II/III e mappe/codecs residui. Rifiuto non equivale a supporto.
- **Namespace/NTFS:** bootstrap MFT ATTRIBUTE_LIST, ulteriori liste/stream/corpus; validazione completa delle sorgenti image-backed NTFS; limiti del formato nativo e compatibilità di upgrade ABI sopra descritti.
- **Prestazioni:** decode iniziale, seek, revalidazione e budget latency non certificati da questi test funzionali.
- **M8.4:** live/Recovery/installato/USB/4Kn/input/fault/grafica, backup indipendente e passaggi finali richiesti dall’utente.

**Nessun completamento M8, bump 10.3, nuovo commit/push, release GitHub, video Drive o Vercel dichiarato/eseguito da questo checkpoint.**
