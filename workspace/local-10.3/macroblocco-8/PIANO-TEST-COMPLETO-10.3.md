> **Campagna corrente — accettazione APERTA:** [M8-IMAGE4-AUTENTICO-LATENZA.md](M8-IMAGE4-AUTENTICO-LATENZA.md). Catena Apple/policy/payload/audit Image4 autentici: host e live PASS sulla ISO `6137873e…`, dopo un timeout guest conservato e una correzione algoritmica. Regressione host e confronto latenza isolato in esecuzione; installata/Recovery e altri residui dei 61 gate non sono chiusi. Nessun bump/push/release 10.3.

> **Riparazione precedente:** [M8-RIPARAZIONE-CACHE-MATRICE.md](M8-RIPARAZIONE-CACHE-MATRICE.md): corretta l'amplificazione I/O della cache sorgente, HFS live/Recovery 30+30 PASS, Fusion completo 19+19 PASS, nuova regressione host unica 58/58 PASS. Il piano dei 61 gate resta vincolante e non è dichiarato completamente accettato.

> **Aggiornamento successivo:** [M8-FUSION-SIGILLO-CORPUS.md](M8-FUSION-SIGILLO-CORPUS.md). Implementazione Fusion RO e audit con ancora esterna, corpus macOS sealed autentico, nuova build e regressione corrente. Le indicazioni sotto sul rinvio della matrice al prossimo turno sono storiche e superate dalla successiva richiesta di eseguire nello stesso turno. Nessuna accettazione finale M8 viene dedotta.

> **Aggiornamento APFS corrente:** vedere [M8-APFS-AVANZATO.md](M8-APFS-AVANZATO.md). La precedente matrice host è stata interrotta su richiesta dopo 5 PASS; non è una matrice completa. La nuova implementazione APFS invalida l’applicabilità dei PASS guest HFS alla nuova ISO. Il prossimo turno parte con la matrice fresca da zero, senza ereditare questi PASS. Fusion e gli altri residui espliciti rimangono aperti.

# M8 — piano completo di implementazione, test e consegna 10.3

> **Commit richiesti eseguiti e pushati: `4019a298…`, poi `01012d56…` (HFS avanzato)**, verifica remota indipendente/albero/fsck PASS. Implementati journal HFS+ read-only e Finder alias v2; nuove suite host PASS, live/Recovery ottica30comandi ciascuno PASS e nuova ISO `b9eeea68…`. Corpus Apple originale PASS; matrice55suite host in esecuzione, non ancora accettata. Stato guest/matrice corrente e limiti nel rapporto **[M8-HFS-JOURNAL-ALIAS.md](M8-HFS-JOURNAL-ALIAS.md)**, matrice61gate `evidence-m8-hfs-journal-alias/test-matrix-hfs-current.json`. I riferimenti sottostanti al tip503ce8e3 e alla ISOe53f9059 sono storici, non PASS automatici del nuovo artefatto. APFS avanzato e accettazione finale restano aperti.

> **Aggiornamento: push riuscito dopo autorizzazione GitHub CLI.** `main` remoto = `503ce8e3a7e5d5147119b20ea759803ff66016fd`, verificato via Git e API autenticata; clone remoto nuovo, albero identico e fsck PASS. Bundle incrementale locale eliminato solo dopo queste verifiche. Le sezioni sul precedente blocco di autenticazione restano storiche. Le successive modifiche avanzate NTFS restano non committate e non sono incluse in questo push. Ricevuta: `evidence-m8-ntfs-namespace/push-verified.json`.

**Stato: piano eseguibile, NON accettazione superata.** Nuova istruzione: commit di checkpoint subito, poi varianti avanzate Apple/container/NTFS, test completo, video M8 su Drive e pubblicazione10.3 con commit finale. Nessun requisito eliminato per raggiungere un verde nominale.

## 1. Baseline e lettura completa

Riletti integralmente tutti i **17 Markdown** presenti prima di questo piano (235.779 byte, 1.806 righe), ricorsivamente. I paragrafi identici sono stati letti una volta e deduplicati soltanto nella copia di consultazione esterna; originali invariati. Inventario size/SHA/righe: `evidence-m8-advanced/markdown-read-inventory.json`. La tracciabilità per riga dei riferimenti residui è in `requirements-traceability.json`, la matrice in `test-matrix.json`.

Commit checkpoint locale **503ce8e3a7e5d5147119b20ea759803ff66016fd**, parent reale **558d813d4481449344a5d5c84b71212b35605f8a**, recuperato da GitHub senza creare una storia nuova. Sorgenti/evidenze M8 e rimozione screenshot già autorizzata; upload personali/credenziali esclusi. Git-dir esterno; bundle persistente privato con boundary e istruzioni. Nessun push/release effettuato da questo checkpoint. Permessi executable storici recuperati dal parent, non dedotti dal filesystem di snapshot.

La ISO precedente3989621e… è la baseline testata, NON una10.3 finale. Export corretto e due DMG Apple nei tre modi sono PASS circoscritti. La precedente52/52 e i PASS4Kn sono storici rispetto alle ultime due correzioni. Il gate UI completo è fallito; i quattro sottocontrolli UI e il backup separato passati non ne cambiano l'esito. La paginazione arriva a42,138s; il prototipo non è ancora produzione.

### Aggiornamento corrente: paginazione produzione e AppleDouble

Ricevuta: **[M8-PAGINAZIONE-APPLEDOUBLE.md](M8-PAGINAZIONE-APPLEDOUBLE.md)**. Il prototipo è ora integrato in produzione: test differenziali live/snapshot, OOM/I/O e overlay PASS; letture late-page4407→24 e5509→34. Confronto isolato fra due installazioni GUI TCG con soli tre file di produzione diversi e workload completo identico: pagina18 Finder mediana24,1950→0,3289s, chooser23,6158→0,3407s (5campioni ciascuno). Non sono tempi hardware/FPS/IRQ-off. Manager AppleDouble122casi e lifetime FS2 a due inode PASS normale/sanitizer. Installazione GUI/NVMe/Recovery interna sulla ISO `e53f9059…` PASS5controlli; sette regressioni mirate PASS, non nuova matrice finale. AppleDouble live/Recovery ottica34comandi ciascuno PASS con backing invariato; gate completo scalabile UI/backup6controlli PASS e chooser fresh+coldboot separato PASS. Matrice61gate aggiornata senza ereditare implicitamente i PASS storici: `evidence-m8-pagination-appledouble/test-matrix-current.json`. Trasferimenti/cataloghi/varianti avanzate e altri gate residui restano aperti. I paragrafi baseline precedenti e l'assenza push descrivono lo stato storico iniziale, superato dalle ricevute correnti.

## 2. Ordine vincolante

1. **Checkpoint Git** e ripristino indipendente verificato.
2. **Apple/container/NTFS**: iniziare dalle lacune implementabili isolate (MacBinary I, pairing AppleDouble/resource fork, stream nominati/liste), poi Apple avanzato (journal HFS, alias, sealed/Fusion/snapshot/firmlink APFS). Test di componente a ogni intervento, non rinviati a fine lavori.
3. **Performance e chiusura funzionale**: integrare la paginazione solo con i controlli di semantica/errore; affrontare costo iniziale/seek/revalidazione preservando integrità e pin.
4. **Regressione host unica** sul codice sigillato + build pulita; nuova matrice guest sequenziale, non più VM concorrenti sul banco limitato.
5. **Passaggio10.3**, nuova build e accettazione finale dell'artefatto effettivamente versionato; non rinominare soltanto la ISO10.2.6.
6. **Commit/push finale e backup indipendente**, video italiano M8 reale, upload Drive verificato e release10.3 ISO/checksum/note. Niente Vercel per questa consegna.

## 3. Regole per gli esiti

- Stati distinti: NON IMPLEMENTATO, PIANIFICATO, RUNNING, PASS HOST, PASS GUEST, FAIL, BLOCKED HARDWARE, ACCETTATO SOFTWARE. La matrice appena creata parte PIANIFICATA, non eredita automaticamente i PASS vecchi.
- Ogni run: comando effettivo/adapter diff, commit+hash sorgenti, toolchain, ISO SHA, fixture provenance, ambiente, durata, exit code, risultati dei singoli assert, hash backing prima/dopo. Timeout e test interrotti sono FAIL/INTERRUPTED, mai saltati silenziosamente.
- Asserzioni fresche: Terminale pulito e attesa footer pronto, conferma scrittura con lettura successiva, titolo esatto chooser, hash completo e coldboot. Nessun vecchio hash riconosciuto nel buffer.
- Host normale e O1/O2 ASan+UBSan dove previsto. Trampoline reale in UBSan e memoria su stack host in ASan: niente claim ASan sul cambio stack. Dichiarare quando oggetti codec upstream non sono strumentati.
- Per ogni formato nuovo: almeno un positivo con navigazione e contenuto esatto, due boundary/EOF, negativi strutturali, I/O, sweep OOM e assenza leak/pin/device pubblicati su errore. Fixture autore separato + riferimento indipendente; corpus autentico necessario, non solo fixture strutturali.
- Test host≠guest≠hardware. QEMU non certifica USB3.1, DMA reale o massimo IRQ-off fisico. Le prove fisiche mancanti rimangono bloccate esplicitamente; nessun verde fisico inventato. Cifratura/password Apple resta esclusa come concordato; legacy FS nativo ritirato mai reintrodotto.
- Non modificare handler HID/input, font o pin storici. Ogni estensione storage futura che impatta contratti richiede revisione esplicita e mutation tests, non refresh indiscriminato della baseline.

## 4. Matrice completa

Ogni riga è un gate di accettazione, non un singolo caso sufficiente. I nuovi test marcati NUOVO sono lavoro da implementare, non comandi già disponibili.

| ID | Requisito | Esecuzione prevista | Criterio di uscita |
|---|---|---|---|
| SAFE-01 | Integrità M0, input/HID, font, upstream, pre-auth | python3 tests/test-m0.py; bash tests/test-10.3-foundation.sh | Hash storici invariati, sole sei estensioni storage già revisionate; mutation rejection attivo; niente facade input ritirate |
| SAFE-02 | Risorse, stack e ABI comuni | test-namespace-wide.sh; test-fs-gate.sh; test-m3-acceptance.sh | PATHLEN2048/NAMELEN1021 e confini esatti; niente overflow/troncamenti; stack/ownership; app/kernel/Recovery stessa ABI |
| SAFE-03 | Workspace e isolamento | misura ricorsiva + hash input/upload/font; nessun disco utente | Sempre <128.000.000B, fixture/media esterni; hash sorgenti prima/dopo ogni matrice; max un guest attivo |
| APPLE-01 | HFS/HFS+/HFSX ordinari, APM e embedded wrapper | test-apple-volumes.sh + manager + guest 3 modalità | List/stat/read/EOF/hash indipendenti e case/Unicode corretti; APM RO, mai candidato installabile |
| APPLE-02 | Hardlink file/directory HFS, private dir e cicli | fixture reader e guest | File effettivamente leggibili, private dir nascosta, ELOOP senza leak; non solo riconoscimento |
| APPLE-03 | FastUnicodeCompare TN1150 e Unicode APFS9 | tools/check-hfs-fuc-table.py; test-apple-ro-features.sh | Tabella pinned, ignorabili, decomposizione/combining/supplementari e differenze case-sensitive |
| APPLE-04 | Resource fork/xattr/symlink confinati | test-apple-volumes.sh; test-apple-ro-features.sh | Fork indipendenti, link volume-relative, no escape, nessun dato raw compresso/cifrato esposto |
| APPLE-05 | decmpfs 1/3/4/7/8/9/10/11/12/13/14 | test-apple-ro-features.sh; test-lzbitmap.sh | Carrier inline/resource; cross64KiB/EOF/OOM/I/O/troncati; corpus19 coppie ZBM upstream hash pinned |
| APPLE-06 | HFS journal dirty: vista coerente non distruttiva | NUOVO reader/replay-overlay + corpus indipendente | Journal committed riprodotto in overlay RO; incompleti/cicli/checksum errati rifiutati; source SHA invariato. Il solo rifiuto dirty NON chiude il caso |
| APPLE-07 | Finder alias e metadati speciali | NUOVO parser alias + fixture/corpus | Risoluzione reale deterministica confinata, alias stale/esterni/ciclici senza attraversamento arbitrario; elenco campi supportati |
| APPLE-08 | APFS checkpoint lineare e descriptor tree | test-apple-volumes.sh + fixture albero | NX/OMAP/XID e type/subtype/Fletcher, fino100slot; fallback coerente al checkpoint valido, errori senza volume vuoto fittizio |
| APPLE-09 | APFS sealed/hashed-fext tree | NUOVO reader + corpus sealed con riferimento indipendente | Letture reali extent fext e integrità metadati; hash contenuto indipendente; distinguere verifica del sigillo crittografico da semplice lettura RO |
| APPLE-10 | APFS Fusion multi-store | NUOVO resolver multi-device lifetime-owned | Indirizzi tier corretti, entrambi backing pinnati, assenza/store errato rifiutati; no fallback silenzioso a un solo store |
| APPLE-11 | Snapshot APFS reali | NUOVO reader metadata snapshot | Selezione root/XID snapshot immutabile e contenuto diverso dal live; non confondere snapshot Apple con copie FS2 |
| APPLE-12 | APFS firmlink | NUOVO resolver volume-group | Attraversamento coerente System/Data, identità di gruppo, no escape/cicli; partner mancante errore esplicito |
| APPLE-13 | Corpus autentico Apple | test-image8-real-apple.sh; image8_real_apple_guest.py | SF-Mono/NY originali SHA pinned, intero pkg confrontato con7zip; live/installato/Recovery 17 comandi freschi ciascuno; corruption refusal/backing invariato; ampliare corpus APFS indipendente |
| CONTAINER-01 | RAW/IMG/ISO e indirizzamento grande | test-image8-manager.sh; test-image8-checksums.sh | 129MiB e17TiB sparse/sintetici, nessuna allocazione whole-image; separazione policy dischi fisici |
| CONTAINER-02 | UDIF XML/bplist/resource-fork e multi-blkx | test-image8-checksums.sh; test-image8-manager.sh | XML>16MiB,20.000run,200mappe; bounds, overlap, object refs/cicli e cleanup su ogni errore |
| CONTAINER-03 | ADC/zlib/bzip2/LZFSE-LZVN/XZ-LZMA2 | test-image-stream.sh + manager bulk + guest | Cinque codec4MiB e129MiB, fine stream/input/checksum, grandi dizionari e OOM esplicito; nessun limite totale64/128MiB |
| CONTAINER-04 | CRC UDIF data/blkx/master e IGNORE vs ZERO | test-image8-checksums.sh; corpus Apple | IGNORE escluso CRC logico, ZERO incluso; unknown/absent dichiarati non verificati, CRC non autenticazione |
| CONTAINER-05 | UDIF segmentati prima/ultima/resource/binary | make-image-container-fixtures.py; test-image8-manager.sh | Concatenare data fork, stream cross-part, UUID/numero/conteggio/offset/CRC; pin tutte parti e rollback/OOM |
| CONTAINER-06 | Descrittori distribuiti/duplicati tra segmenti | NUOVO merge metadata set + fixture | Unione mappe non sovrapposte, checksum/master nell’ordine corretto; duplicati conflittuali rifiutati, nessuna perdita mappe |
| CONTAINER-07 | Risoluzione ulteriori naming segmenti | NUOVO resolver deterministico | Naming documentati più esplicita selezione insieme se ambigua, no discovery di file arbitrari; missing/order/identity negative |
| CONTAINER-08 | NDIF bcem10–12 zero/stored/ADC | test-image8-manager.sh + guest | Dati decodificati e file interno corretto; END/range/bounds, nessuna verifica inventata senza checksum |
| CONTAINER-09 | MacBinary I / II / III | NUOVE fixture I + test-image8-manager.sh | Fork/padding128 corretti; I senza CRC mai certificato; II/III conservano CRC16/versione/secondary header; malformed cleanup |
| CONTAINER-10 | AppleSingle v1/v2 e AppleDouble | NUOVO pairing + test-image8-manager.sh | Single fork in entrambi ordini; Double sidecar pinned per intero lifetime con data separato, duplicati/overlap/bounds/identità |
| CONTAINER-11 | NDIF resource fork esterno/namedfork | NUOVO sorgente-fork manager | File dati + resource fork nativo/sidecar realmente letti; entrambi frozen e protetti da detach/unmount/eject; no implicit unpinned lookup |
| CONTAINER-12 | Altri tipi/checksum storici nei MD | inventario formati + nuove fixture | Ogni tipo richiesto con parser/codec reale e hash contenuto; non chiudere per firma o safe rejection |
| NTFS-01 | FILE8KiB, USA e resident6000B | test-ntfs-advanced.sh | Dati esatti/EOF/offset, torn USA e I/O falliti; mount-owned scratch e release su mount fallito |
| NTFS-02 | DATA ATTRIBUTE_LIST base/estensione | test-ntfs-advanced.sh | Resident e nonresident, VCN coverage/ordine/id/sequence/base refs; overlap/gap/stale rifiutati |
| NTFS-03 | MFT frammentato e bootstrap liste | test-ntfs-advanced.sh | Extension FILE raggiungibile da prefisso inizializzato; nessuna ricorsione su MFT non mappata; OOM cleanup |
| NTFS-04 | Liste estese della ATTRIBUTE_LIST stessa | NUOVO resolver multi-record list | Chiusura deterministica delle dipendenze, copertura completa, cicli/gap/sequence errati rifiutati; non fissare un cap arbitrario che nasconda il residuo |
| NTFS-05 | LZNT1/sparse/initialized tail | test-ntfs-advanced.sh | Unità compressa attraverso due DATA record, chunk4KiB, sparse e coda zero; malformed token/distanza |
| NTFS-06 | Stream nominati $DATA (ADS) | NUOVO lookup/read stream + fixture | Resident/nonresident/compressed/listed, nomi Unicode e :$DATA esplicito; stream diversi non confusi; hash integrale, EOF/OOM/I/O/cleanup |
| NTFS-07 | Namespace lungo e partizioni RW indipendenti | test-namespace-wide.sh; test-foreignfs.sh; test-ntfs-volume.sh | Componente1020B/path2047B, roundtrip1708B foreign; niente troncamento. Nativo47B resta limite da affrontare/compatibilità esplicita |
| NTFS-08 | Immagini da NTFS, anche ADS dopo implementazione | manager/ImageSource + guest NVMe e USB | Verify/attach/hash/detach da fonte reale; backing pinnato e write freeze; rescan/unplug/annidamento; niente delega silenziosa a libntfs globale |
| LIFE-01 | Sorgenti native/snapshot/foreign/annidate | test-image-source-lifetime.sh + manager | Writer preesistente impedisce pin; delete/recursive restore/checkpoint bloccati dove dovuto; rename inode-safe, snapshot mantiene contenuto dopo live mutate/GC |
| LIFE-02 | Fault/OOM/registry e sorgenti-stack | manager UBSan-stack/ASan-memory | Sweep ogni boundary fino successo; no allocazioni/FD/pin/device residui; stack reale distinto verificato in UBSan, upstream sanitizer scope dichiarato |
| LIFE-03 | Concorrenza/sessione/kill | test-fs-gate.sh; fs_gate_guest.py; guest aggiuntivo lock/unlock | UP e SMP, due Terminali, morte holder/waiter, session lock/unlock, contesa, continuazione fino cleanup; no promessa cancellazione immediata scritture |
| DRIVER-01 | AHCI/NVMe timeout/fault/late DMA | test-native-storage-faults.sh; test-nvme.sh; native_storage_fault_guest.py | Deadline, queue/CID/wrap/4Kn, nessun replay esito ignoto e isolamento bounce dopo timeout; input osservabile durante attesa UP |
| USB-01 | BOT/SCSI/bulk xHCI/EHCI canonici | test-usb8-storage.sh; test-usb8-bulk.sh; test-usb-executor.sh | Unico worker owner, mailbox/bounce128KiB, STALL/reset/drain, capacity16,4Kn RMW, preserve IF, no copy parziale su errore |
| USB-02 | Matrice filesystem/settori/controller | usb8_storage_guest.py + matrix adattata | 2controller × FAT32/NTFS/exFAT/TMCFS2 ×512/4096, live/installato/Recovery dove applicabile; read/write/flush/remount/coldboot/fsck indipendenti |
| USB-03 | Fault e unplug durante I/O/input | usb_executor_fault_guest.py; usb_delayed_nbd.py | Entrambi controller: timeout6s, Ctrl-C mailbox attiva, device_del reale, offline/generazione/drain; input prima/dopo, source invariato o write outcome onesto |
| USB-04 | Hardware fisico separato | checklist controller/media reale | Misure IRQ-off reali, cavo/power-loss/lateDMA, EHCI/xHCI/USB3.1 effettivi; non eseguibile con il solo QEMU, mai auto-PASS |
| UI-01 | Mount/unmount CLI/Finder/toolbar | test-foreignfs.sh; mount8_guest.py | Stato reale, flush/FD/protetti, no invalidazione altri volumi, rollback, no fake toggle; toolbar responsive a quattro larghezze |
| UI-02 | Sidebar USB/Espelli/drag miniature | test-finder-menus.sh; test-drag8.sh; guest hotplug/Finder | Dispositivo+volumi aggiornati, eject device-wide distinto umount; busy/flush refusal; BMP/QOI/testo/cartelle/fallback senza I/O draw e tracce |
| UI-03 | Spotlight/scorciatoie/tema/sfondo | test-appearance8.sh; appearance8_guest.py; priority8_guest.py | Font proporzionale/caret/click/viewport UTF8; 8azioni verticali equivalenti Apple/Windows; accento cambia sfondo originale; Libreria senza velo e lente Calcolatrice corretta |
| UI-04 | Mission Control/Dock/cursori/animazioni | test-mc8-optics.sh; test-cursor7.sh; mc8_optics_guest.py; animation_performance_guest.py | Scena destinazione attuale, niente rettangolo Dock o ghost; endpoint esatti; cursor nativo RGBA/hotspot, mai overlay sintetico |
| UI-05 | Chooser/paginazione/copie/cataloghi | fs2_backup_ui_guest.py; filepanel_roundtrip_guest.py; finder_transfers_guest.py; diskutility_catalogue_guest.py | Gate intero pulito senza timeout, nome esatto+hash fresco+coldboot128KiB,1100file,20/43snapshot,collisioni/clipboard/lock. Vecchio fallimento non sovrascritto |
| INSTALL-01 | Installazione e Recovery512/4Kn | fs2_install_guest.py; recovery_no_install_guest.py | Target mai formattato host, account/import, OpenCore BootOrder, coldboot senza ISO, Recovery interna reinstall+SHA dati invariata; ottica senza target non installa |
| INSTALL-02 | Backup locale crea/modifica/ripristina | fs2_backup_ui_guest.py + gate backup specifico | Shared-root CoW, markerBEFORE/AFTER, coldboot, account/file128KiB/snapshot verificati; follow-up separato non sostituisce gateUI completo |
| INSTALL-03 | Export exFAT volume e snapshot | volume_export_guest.py; test-foreignfs.sh | Due vere nuove partizioni, budget240s invariato, fsck5filesystem, origine/destinazione preesistente invarianti, flush/readback/pubblicazione ultima |
| PERF-01 | Decode validazione/seek/run-switch | test-image-stream.sh + benchmark CPU + guest ripetuto | 5ripetizioni per codec, bytes/alloc/picco, cold/warm e random rewind; integrità preservata prima output; niente budget gonfiato |
| PERF-02 | Paginazione FS2 | prototipo differenziale + integrazione + gateUI | Eliminare riletture per-entry del prefisso senza cache stale; live/snapshot/root overlays, skip/cap/EOF/OOM/fault; poi confronto stesso setup guest |
| PERF-03 | Reattività e grafica | appearance8_benchmark.py; fs_gate_guest.py; input/storage stress | Almeno5ripetizioni stessa ISO/VM/controller; mediana/p95/max, carico e overhead dichiarati; target progettuale UI indipendente FS p95<=1s, pagina1100file p95<=2s TCG, confrontare baseline; obiettivi non PASS preesistenti |
| FINAL-01 | Regressione unica e build finale sigillata | test-m8-implemented.sh OUT FIXTURES + M0 + build pulita | Tutte suite correnti0; ogni caso nuovo incluso; sorgenti non mutate; warning contati; SHA ISO/kernel/Recovery/EFI e BaseSystem qemu-img indipendente |
| FINAL-02 | Matrice finale medesimo artefatto | runner sequenziale live/installato/Recovery × UP/SMP × trasporti/settori | Ogni requisito supportato rintracciato a ricevuta corrente; test falliti persistenti; no riuso automatico PASS vecchia ISO; fonte read-only SHA prima/dopo |
| DELIVERY-01 | Versione10.3 e commit finale | build metadata/docs/version contracts + rigressione artefatto versionato | Bump soltanto dopo chiusura funzionale; ricompilare e ripetere accettazione su10.3 reale; commit/push con SHA remoto letto, niente force |
| DELIVERY-02 | Backup indipendente ripristinabile | bundle + boundary + clone/unbundle/fsck | Conservare vera shallow boundary; ripristino in repo diverso, tip/tree/hash corrispondenti; remoto non equivale a backup locale |
| DELIVERY-03 | Video M8 italiano su Drive | registrazione reale VM dalla ISO accettata + ffmpeg | Solo M8, cursore nativo, testo italiano rivisto e nessuna funzione assente; size/hash upload verificati e link restituito, no font/DMG Apple ridistribuiti |
| DELIVERY-04 | Upload10.3 ISO/checksum/note | destinazione storica GitHub release; copia Drive secondo consegna | Non cambiare release10.2.6; nuova10.3 con ISO hash identico artefatto testato, checksum/limitazioni vere; lettura metadata remoto e link verificati; nessun Vercel |

### Ultimo avanzamento: namespace NTFS e peso checkpoint

Aggiornamento successivo: **[M8-NTFS-NAMESPACE-PUSH.md](M8-NTFS-NAMESPACE-PUSH.md)**. Il limite al solo reader RO del pacchetto precedente è superato nei percorsi provati: stat/read namespace NTFS e attach da stream nel Terminale live e Recovery ottica PASS, 15 comandi ciascuna, stessa ISO `3447ee53…`, backing invariato. Manager ampliato **100 casi PASS**, incluso probe NTFS con allocator/rilascio e `$MFT` frammentato. Namespace normale/sanitizer con strumenti indipendenti, NTFS RW originale, lifetime, namespace estesa e M0 PASS. Non sono la nuova matrice finale completa o l'accettazione fisica.

**Push checkpoint completato:** `503ce8e3a7e5d5147119b20ea759803ff66016fd` su `main`, dopo autorizzazione GitHub CLI; Git/API/clone remoto indipendente/albero/fsck PASS. Ricevuta `evidence-m8-ntfs-namespace/push-verified.json` e `private-backup/git-history/m8-checkpoint.json`. Bundle locali rimossi solo dopo verifica del remoto: i precedenti riferimenti a blocco credenziali e backup incrementale sono storici. Nessuna riscrittura o cancellazione del commit; modifiche successive ancora non committate/non pushate.

### Avanzamento precedente: primo pacchetto avanzato

Ricevuta dettagliata: [M8-AVANZATE-CHECKPOINT-PIANO.md](M8-AVANZATE-CHECKPOINT-PIANO.md); indice hash `evidence-m8-advanced/manifest.json`.

- Checkpoint locale `503ce8e3…`, bundle ripristinato/fsck PASS; nessun push/release.
- Nuovo MacBinary I Disk Copy e controlli II/III/secondary header: **96 casi host manager PASS**, nuova ISO sperimentale `b8acc347…`, **live e Recovery ottica 28 comandi PASS ciascuno**, backing invariato. Non è il retest installato o un corpus storico autentico.
- Stream NTFS nominati: implementazione **nel reader privato RO**, suite avanzata e confronto integrale indipendente mkntfs/ntfscp/ntfscat PASS; integrazione namespace/ImageSource ancora aperta.
- Dieci passaggi influenzati e build exit 0; poi **53/53 suite host implementate PASS**, exit 0, 2.500,593 s, sorgenti invariati. È una ricevuta host attuale, non sostituisce funzioni mancanti né matrice guest/prestazioni/hardware.
- Test-matrix JSON aggiornata soltanto nei gate parzialmente coperti. **Tutti i criteri finali sopra restano vincolanti**; nessun video finale o upload 10.3 effettuato.

## 5. Matrice trasversale e criteri di completezza

- Modalità: **live ottica, installato nativo, Recovery ottica senza installazione, Recovery interna**. UP per contesa/reattività, SMP per ownership/race. Avvio BIOS/UEFI secondo i gate esistenti, NVRAM/OpenCore e BootOrder conservati.
- Trasporti: NVMe/AHCI e USB xHCI/EHCI; settori512/4096. Matrice positiva su FAT32/exFAT/NTFS/TMCFS2; sorgenti RO aggiuntive FAT12/16, ISO, HFS/APFS, boot/native/snapshot/annidate. Non è necessario il prodotto cartesiano privo di significato: ogni combinazione realmente disponibile deve avere caso positivo e ogni combinazione non disponibile deve avere motivazione, mai un PASS implicito.
- Lifecycle: attach→stat/list/read/hash→verify→busy refusal→detach; più writer preesistente, OOM, corruption, backend timeout, unplug, kill e session lock. Per segmenti/sidecar tutti i backing restano pinned fino all'ultimo rilascio.
- RW/export: destinazioni disposable, write→flush→readback, fsck indipendente dopo shutdown, invarianti delle partizioni non interessate. Mai retry automatico di write dall'esito sconosciuto.
- Finale software verde soltanto se tutti i requisiti funzionali richiesti sono implementati e ogni riga applicabile ha ricevuta corrente PASS, performance con soglie documentate soddisfatte e nessun FAIL aperto. Un rifiuto sicuro di sealed/Fusion/NDIF/ADS assenti non li rende implementati.
- Hardware rimane una checklist distinta con esiti reali. Se non disponibile non dichiarare “completamente verde” anche fisico o certificazione universale nel video/release. L'eventuale impedimento fisico va portato all'utente, non trasformato in waiver implicito.

### 5.1 Prestazioni: protocollo consapevole di TCG

La richiesta esplicita di tenere conto di TCG viene applicata senza inventare un fattore di conversione verso hardware reale e senza limitarsi ad allungare i timeout.

1. **Algoritmo prima del cronometro:** confronto differenziale con l'enumeratore precedente su live/snapshot, output identico, ordine/skip/cap/EOF, mutazioni tra chiamate, overlay root, OOM e I/O. Obiettivo dell'intervento paginazione: almeno 10× meno letture di blocco sulla pagina avanzata, nessuna cache persistente stale e nessun buffer proporzionale al numero di file. Contatori host non chiamati latenza guest.
2. **A/B isolato:** due alberi sorgenti e build esterne, differenze di produzione limitate a `include/tmcbfs2.h`, `storage/tmcbfs2.c`, `fs/tmcbfs2_runtime.c`. Nessun rollback dell'albero utente. Stesso compilatore, app, input e driver; entrambe le build installate dalla GUI e poi stesso stress dichiaratamente aggiunto offline dopo l'installazione.
3. **VM comparabile:** TCG, CPU max, SMP2, 512 MiB, NVMe, tablet USB e stesso framebuffer. Nessuna compilazione, altro guest o benchmark concorrente durante il cronometraggio. Non è un test KVM o di hardware fisico.
4. **Completamento reale:** click attraverso il cursore/USB nativi, attesa del testo esatto della nuova pagina nel rettangolo della finestra corrente; nel chooser controllare sia numero pagina sia primo file, non una vecchia scritta sullo sfondo. Tempi host monotonic click→bitmap includono QMP, screendump e matcher, escludono digitazione. Non sono IRQ-off, input latency pura, FPS o tempo CPU del solo filesystem.
5. **Serie distinta:** prima traversata fino alla pagina 18 registrata a parte; cinque campioni successivi pagina17→18 per Finder e chooser, con mediana, massimo e p95 empirico nearest-rank. Con n=5 il p95 coincide col massimo: non presentarlo come stima robusta della coda. Ordine delle build dichiarato; campioni aggiuntivi alternati se il rumore host rende ambiguo il confronto.
6. **Criterio:** identità dei risultati e integrità dei file restano obbligatorie. Confrontare rapporto A/B e contatori, poi riportare i valori assoluti TCG rispetto agli obiettivi progettuali già indicati. Una baseline lenta sotto emulazione non certifica un difetto hardware; un miglioramento relativo non cancella eventuali blocchi UI. Le soglie hardware e la grafica richiedono prove separate. I timeout del controller non diventano soglie di performance o PASS.

## 6. Consegna e verifiche remote

Prima di pubblicare controllare versione/build in EFI/kernel/Recovery/app/README/note/contratti e ricostruire l'ISO. Commit checkpoint e commit finale non vanno confusi. Push fast-forward solo dopo lettura del main remoto; se è avanzato, preservare storia e riesaminare integrazione. Nessun force-push.

Video italiano solo dopo accettazione completa: riprese del prodotto reale, cursore nativo, dimostrazioni M8 (grafica, Spotlight/scorciatoie, mount/sidebar/eject, contenitori Apple/NTFS, USB, backup/export); niente schermate generate come prove. Non redistribuire DMG/pkg/font Apple usati come fixture. File grandi esterni; usare upload resumable o suddivisione verificata se supera100MB nel connettore. Dopo upload leggere size/MD5 remoto e metadati, restituire link; hash locale non chiamato SHA remoto ricalcolato.

La release10.3 deve contenere l'ISO effettivamente testata, SHA256SUMS, note e limiti verificati. Backup Git ripristinato in repository separato con boundary reale e fsck. Credenziali, originali Apple e dischi di test mai nel commit/release/video.
