> **Checkpoint corrente M8.3b.7:** [driver, Apple, contenitori, NTFS e regressione](M83B7-DRIVER-APPLE-NTFS-REGRESSIONE.md). Build `7fd2e6d8…`; 108 controlli integrati e 8/8 guest USB correnti PASS; Nuova matrice unica host 52/52 PASS, sorgenti invariati; namespace/grafica/mount e installazione-Recovery 512/4Kn PASS; altri 8/8 guest USB NTFS/exFAT/TMCFS2-512/4Kn PASS. Recovery senza installazione, trasferimenti Finder, catalogo 43 snapshot e backup Recovery 4Kn PASS. Export exFAT guest timeout 240 s e gate guest chooser/paginazione esteso aperti; nessun test lasciato in corso. APFS checkpoint tree, HFS directory hardlink, LZBITMAP e bootstrap/liste resident NTFS ora implementati: le precedenti voci «mancanti» sono storiche. Restano altre varianti, performance e accettazione fisica; nessuna chiusura M8 né release/commit/bump. Prove: `evidence-m83b7-current/manifest.json`.

> **Checkpoint precedente, non descrive i sorgenti correnti.** Le ricevute qui sotto restano valide esclusivamente per la propria ISO identificata dall’hash storico. Nuova implementazione/ABI e nuove prove: [M83B5-NAMESPACE-ABI-INTEGRATO.md](M83B5-NAMESPACE-ABI-INTEGRATO.md). Nessuna prova storica è riutilizzata come certificazione della nuova build; vecchi percorsi scratch potrebbero non esistere più.

# M8.3b — checkpoint integrato: driver, Apple, contenitori e NTFS

**Stato: implementazione sostanziale su più fronti; M8 NON concluso.** Il blocco richiesto dall’utente comprende anche le varianti ancora aperte elencate sotto: non sono state eliminate, riclassificate come completate o sostituite dal semplice rifiuto dei formati.

## Implementazione effettiva

### 1. AHCI/NVMe: attese fisiche senza Spin IRQ-off esterno

- `sata_io` e `sata_flush` instradano AHCI/NVMe sotto il gate filesystem **task-owned**, compresi letture, scritture e flush. Rimossi gli Spin delle code NVMe; non è stato semplicemente abilitato IF sotto un lock CPU-owned.
- Il polling nativo conserva queue/buffer e riferimenti del task, ma può cedere lo scheduler ogni 2 ms se autorizzato dal contesto syscall. Boot, IF già disabilitato e sezioni sotto Spin **non** ricevono tale autorizzazione. La serializzazione resta globale: non è un nuovo motore I/O asincrono parallelo.
- `bootconfig_disk` usa il gate FS per il proprio scratch statico; nessun `cfg_lock` IRQ-off viene tenuto per una transazione fisica.
- AHCI passa dai contatori di iterazioni a deadline sul clock: 1 s BUSY/stop-engine, 30 s comando. Ogni porta tentata conserva liste, tabelle e **proprio buffer DMA**, anche quando IDENTIFY fallisce. La tabella dei dischi pubblici è separata dall’indice della porta/DMA.
- Una porta scaduta non viene riutilizzata. Una DMA tardiva non può scrivere nel bounce buffer prestato a un altro disco. Non si libera memoria ancora potenzialmente posseduta dall’hardware e non si ripete una scrittura dall’esito ignoto.

**USB non è stato modificato:** il relativo Spin esterno e il coordinamento BOT/core/HCD restano da completare. Rimuoverli senza risolvere sincronizzazione, callback e lifetime sarebbe scorretto. HID/input e baseline protette non sono stati toccati.

### 2. Apple: FastUnicodeCompare HFS

- Integrata la tabella FastUnicodeCompare di TN1150, tramite il riferimento GPL Linux v6.12 fissato da SHA-256; non più semplice lowercase Unicode per HFS.
- Gestiti i caratteri ignorabili e le differenze rispetto al case folding moderno. Il riordino canonico precede il folding: il caso U+0345, che dopo folding diventa uno starter, ha un test dedicato.
- Verificata la corrispondenza numerica delle 2.816 voci e della mappa sui 65.536 input BMP; 16 input ignorabili. Ricevuta `hfs-table.json`, provenienza `vendor/unicode/HFS-FUC-ORIGIN.json`, verifica riproducibile con `tools/check-hfs-fuc-table.py`.
- I test runtime comprendono confronto HFS insensibile/sensibile, ignorabili, normalizzazione, riordino, caratteri supplementari e distinzione dal folding APFS Unicode 9.

Questo chiude **questa lacuna del confronto HFS**, non l’intero insieme Apple avanzato: APFS sealed/Fusion/checkpoint-tree/snapshot/firmlink, journal sporco HFS, directory hardlink, Finder alias e LZBITMAP non sono diventati supportati.

### 3. Contenitori: set UDIF e NDIF effettivamente decodificati

- Nuovo `Image8Set`: conserva una sorgente pinnata per ogni parte; controlla UUID, numero/conteggio, running offset, geometria, bounds e continuità dei data fork prima della pubblicazione.
- Il lettore virtuale concatena **i data fork, non i file contenitore**. Uno stream compresso può attraversare il confine fra parti. CRC dichiarati delle parti vengono combinati; blkx/master restano verificati dal parser esistente.
- Manager integrato con le convenzioni `nome.dmg` + `nome.002.dmgpart`, ecc., e `nome.001.dmg`, `nome.002.dmg`, ecc. Apertura dalla prima parte; pin e cleanup di tutte le parti, anche su errore/OOM.
- Gestito il descrittore XML/plist/resource fork in una sola parte, iniziale oppure finale nei casi provati. Nessuna copia integrale del payload in memoria.
- NDIF: lettura del resource fork conservato in **MacBinary II/III**, controllo CRC16 dell’header, mappe `bcem`/`bcEM`, run zero, stored e ADC. I dati passano dal vero mapper/codec, non da un riconoscimento di firma.
- Per NDIF senza checksum di integrità implementato `verify` continua a dichiarare **non verificata** l’immagine: un header MacBinary valido non viene presentato come checksum del disco.

Limiti espliciti: non discovery di parti con nomi arbitrari, non descrittori duplicati/distribuiti fra parti, non tutte le varianti segmentate/NDIF. Mancano resource fork esterni/AppleDouble, MacBinary I e un corpus storico/macOS più ampio. Le fixture nuove sono autoriali e non una certificazione di interoperabilità universale.

### 4. Namespace privato e NTFS delle sorgenti immagine

- `ForeignFs` dispone di scratch per-record posseduto dal mount, espandibile tramite allocator; eliminato il tetto di 4 KiB nel percorso usato da `ImageSource`. Aggiunti rilascio esplicito e cleanup anche dopo mount fallito.
- Lettura di DATA estesi via ATTRIBUTE_LIST, con verifica della sequence reference, collegamento all’inode base, identità dell’attributo, ordine, assenza di sovrapposizioni e copertura VCN. Lista residente oppure singolo stream non residente della lista.
- Lettura sparse e decompressione **LZNT1** per unità, comprese unità che attraversano due record DATA; initialized length rispettata e coda non inizializzata azzerata. Cifratura esclusa, come da perimetro.
- Nomi del reader privato portati a 1.021 byte: il test di un nome Unicode oltre 100 byte preserva il nome reale, senza alias dovuto al vecchio limite di 47 byte.

**Non è la migrazione ABI globale:** `PATHLEN=144` e `Dirent.name[48]` sono ancora invariati. Restano il bootstrap MFT con ATTRIBUTE_LIST, liste che richiedono a loro volta più record di estensione, combinazioni residenti avanzate e corpus maggiori. Il gate nuovo prova il reader con fixture strutturali; non certifica ogni combinazione NTFS annidata nel guest.

## Prove del checkpoint

Le prove host e guest hanno perimetri distinti; nessuna prova host viene spacciata per osservazione hardware.

| Gate | Esito / perimetro |
|---|---|
| AHCI reale con registri/clock modellati, O1/O2 ASan+UBSan | PASS: IDENTIFY fallito, porte distinte, 500 comandi fra porte, read/write/flush, BUSY e timeout, destinazione invariata su timeout, DMA tardiva isolata nel modello |
| NVMe transport normale/sanitizzato | PASS: high LBA, 4Kn RMW, wrap/phase/CID/MDTS; 30 fault read/write/flush per modalità, nessun retry dopo timeout |
| Gate FS e terminate/reap | PASS: due modalità; 8 thread, 24.000 grant e 48.000 acquisizioni ricorsive per modalità; policy di yield nativo e guardie IF/Spin/boot |
| NTFS avanzato O1/O2 ASan+UBSan | PASS: record FILE da 8 KiB con USA, resident da 6.000 byte, ATTRIBUTE_LIST fra record, LZNT1, sparse/initialized tail, nome lungo, EOF, OOM/I/O/corruzione e cleanup |
| Manager/parser/reader integrati | PASS: **56 casi** in due modalità stack UBSan / memoria ASan; ulteriori 42 iniezioni negative nei set segmentati, sweep OOM, nessun device pubblicato su errore |
| Lifetime TMCFS2 + sorgenti + manager | PASS in due modalità, incluso stack dedicato reale dove compatibile con il sanitizer |
| Apple componenti / volumi strutturali | PASS, inclusi nuova semantica HFS, codec/carrier comuni e regressioni APFS/HFS ordinari |
| ForeignFs RW/export + fsck indipendenti | PASS normale/sanitizzato |
| CRC/parser immagini, cache FAT, M3/VM/accounting, FS2, UI streaming | PASS |
| BOT/SCSI e bulk HCD originali | PASS di regressione host; **non** prova di IRQ-off USB risolto |
| M0 e contratto sorgente | PASS: 563 hash storici + 5 estensioni esplicite, pin input invariati; inventario 183 file / 2.680 letterali |
| Build completa locale | PASS con warning: app/kernel/Recovery/EFI/ISO; nessun bump |

### Guest UP: fault fisico simulato dal backend QEMU

Entrambi i casi usano la **stessa ISO finale del checkpoint**, 1 vCPU, QEMU TCG, input USB retail. Dopo una verifica normale, il backend del disco è limitato a 1 byte/s tramite QMP: il guest esegue normali richieste DMA AHCI/NVMe. I contatori kernel sono solo letti; nessuna scrittura a memoria/registri del guest o iniezione di syscall.

| Driver | Shortcut → Spotlight visibile durante possesso gate | Errore restituito, backend ancora limitato | Yield nativi finali |
|---|---:|---:|---:|
| NVMe | 0,309 s | 31,059 s | 5.527 |
| AHCI | 0,365 s | 31,001 s | 5.515 |

Dopo la rimozione del limite host: Terminale volatile utilizzabile, inventario immagini vuoto e hash dell’intero backing invariato in entrambi i casi. Questi sono campioni end-to-end con costo QMP/pixel incluso, **non** un massimo IRQ-off né certificazione di un HBA reale. La prova di isolamento della DMA tardiva è nel modello AHCI; il guest non dimostra che un particolare HBA abbia completato una DMA dopo il timeout.

### Guest SMP / regressione lunga UP

**PASS sulla stessa ISO finale del checkpoint usata dai due fault guest:**

- **SMP, 2 vCPU: 66 comandi** completati. Cinque codec e SHA-256 del file da 4 MiB; HFS+/APFS ordinari; tre set UDIF da tre parti ciascuno, con descrittore nella prima/ultima parte e naming legacy; due NDIF MacBinary, stored e zero+ADC. In ciascun nuovo contenitore: attach, lettura reale di `proof.txt`, verify con esito appropriato e detach. Completati anche annidamento, rollback del figlio corrotto, pin del padre, hash del figlio, detach in ordine e inventario vuoto. Ricevuta `smp-66-result.json`.
- **UP, 1 vCPU: 12 verifiche** completate. Spotlight visibile durante verify/attach con gate posseduto, campioni 0,438/0,348 s; Ctrl-C aumenta i kill deferrals da 0 a 1; il secondo Terminale in contesa completa; hash esatto del file da **129 MiB** in 5,816 s dal comando ai pixel attesi; detach e inventario vuoto. Ricevuta `up-129MiB-result.json`.
- Hash completo del rispettivo backing invariato in tutti e quattro i guest finali (SMP, UP lungo, fault AHCI, fault NVMe). Sorgenti, ISO e debug kernel confrontati con i fingerprint del checkpoint.

La prima build intermedia aveva già completato 66 comandi SMP, ma il suo hash è diverso e la ricevuta è conservata esclusivamente come `INTERMEDIATE-live-containers-result.json`: **non viene usata come prova della build finale**.

## Artefatti e provenienza

- ISO finale del checkpoint, soltanto nello scratch esterno: `/var/tmp/tmc-m83-unified/final-build/tinymacOS-10.2.6-x86_64.iso`.
- SHA-256 ISO: `8b7817334850f1ffb8d3313a8eb200ac4f732242a3c20106c3c92508c1ebef7d`.
- SHA-256 debug kernel: `48b4afd45983f2fa7947db31aad68c738bf8ce9455fc099a89b77f08db9d4237`.
- Ricevute persistenti: `evidence-m83-unified/`; sorgenti del checkpoint e fixture autoriali compattate, hash, log, JSON dei guest e schermate. ISO e oggetti non sono nel workspace persistente.
- La patch `gate-native-parent-verified.patch` copre solo i file gate/driver con parent ricostruito o copiato e SHA confrontato con il manifest precedente. Il bundle `checkpoint-sources.tar.gz` e `source-sha256.json` documentano anche gli altri file: la patch parziale non viene presentata come diff completo.
- I rapporti e le prove precedenti restano storici, senza sovrascrittura dei rispettivi manifest.

## Residui che bloccano la chiusura richiesta

- [ ] IRQ-off/sincronizzazione/lifetime USB fisico, hot-unplug e fault più ampi; concorrenza/sessione/cancellazione estese.
- [ ] APFS sealed, Fusion, checkpoint descriptor tree, snapshot e firmlink.
- [ ] HFS journal sporco, directory hardlink, Finder alias; LZBITMAP e corpus Apple reale più ampio.
- [ ] Varianti UDIF segmentate e NDIF non coperte dai percorsi sopra.
- [ ] Migrazione `PATHLEN`/`Dirent` e namespace end-to-end; NTFS bootstrap/liste/varianti residue.
- [ ] Costi di prima validazione, seek/revalidazione e corpus prestazionale M8.3b.1.
- [ ] M8.4: matrice finale live/Recovery/installato/USB/4Kn/fault/input/performance/grafica.

**Nessuna release, versione 10.3, commit/push, upload, video o pubblicazione.** Il codice successivo al commit di sicurezza storico rimane non committato; qui non è disponibile il metadata Git necessario per affermare un nuovo push.
