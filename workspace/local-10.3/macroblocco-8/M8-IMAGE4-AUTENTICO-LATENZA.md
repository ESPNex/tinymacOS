# M8 — Image4 autentico, costo dell’audit e latenza codec

**Stato: accettazione software complessiva APERTA. Nessuna pubblicazione 10.3, push o release.** La versione pubblica rimane 10.2.6. Questo rapporto non chiude i 61 gate e non eredita automaticamente i PASS delle campagne precedenti.

## Chiusura incrementale richiesta: niente ripartenza da zero

La nuova richiesta viene eseguita riusando i PASS validi sulla stessa ISO. Non si riavvia la regressione host già in corso e non si duplicano Image4 live, runtime, M0, manager reale, confronto codec o installazione già completati/affidati alla prima sequenza.

La revisione per criterio ha chiuso **29 gate software su 61**: SAFE-01, SAFE-02, NTFS-01, NTFS-02, NTFS-03, NTFS-05, APPLE-03, NTFS-06, LIFE-02 (criteri host del piano), APPLE-09 (autenticazione/audit completi anche nelle tre modalità VM), FINAL-01 (regressione unica, build, hash, warning contati e BaseSystem indipendente), INSTALL-02 (backup locale reale, modifica, ripristino e verifica dopo cold boot) UI-05 (tutti e quattro gli script completi PASS, incluso Finder con cold boot), INSTALL-03 (export volume e snapshot in due vere nuove partizioni) INSTALL-01 (installazione512/native4Kn più Recovery ottica senza target), UI-03 e UI-04 (interfaccia e composizione reali, tre script VM più foundation host) DRIVER-01 (fault NVMe/AHCI, prove host e VM UP), USB-01 e USB-03 (protocollo/worker e quattro scenari fault/cancel/unplug xHCI/EHCI). Il controllo supplementare della provenienza FUC confronta 2.816 elementi e tutti i 65.536 input BMP con il sorgente upstream pinned; non ripete la regressione runtime già valida. Il tentativo cataloghi fallito prima del boot rimane conservato, distinto dal successivo PASS con fixture isolato; non si dichiara pulito il vecchio tentativo. CONTAINER-04 non viene contato chiuso dal solo PASS CRC sintetico: il piano richiede anche corpus Apple autentico, ancora in coda nelle modalità correnti. Ricevute fresche nella matrice corrente; questo non attribuisce certificazioni hardware o ulteriori varianti non eseguite e non chiude le obbligazioni trasversali FINAL-02.

Sono accodati **65 scenari VM residui**, non «65 gate»: GUI/backup/chooser/cataloghi/export/paginazione, vera installazione 4Kn, fault AHCI/NVMe e USB, concorrenza UP/SMP, famiglie HFS/APFS/container nei modi mancanti, corpus Apple originale e 16 configurazioni USB filesystem/controller/settore. Il coordinatore ha superato l’attesa della sequenza precedente e sta eseguendo i residui in serie, senza VM concorrenti; al primo nuovo FAIL si ferma per correzione mirata. Gli adattamenti installata/Recovery usano cloni privati del target realmente installato, nessuna ISO collegata, controlli originari conservati e trasformazioni degli identificatori disco registrate. Gli adattatori sono test code esterno, non modifiche al sistema/input; le loro prove VM restano da eseguire, non PASS anticipati.

Riuso automatico solo con identità di ISO, script, adattatore e variante, non con la sola presenza di un vecchio file. Stato e policy: `evidence-m8-image4-auth/vm-residual/status.json` e `incremental-reuse-policy.json`. **NTFS-04, CONTAINER-12 e il corpus Fusion autentico rimangono bloccanti software/corpus**, non diventano verdi contando i test; il gate fisico non è sostituito da QEMU. Nessuna chiusura 61/61 dichiarata.

## Artefatto corrente

ISO `6137873e4244113b807ff94661922fefd5edbe4854878b2a7e18a7b22d3dc513` (SHA-256). Ricevuta: `evidence-m8-image4-auth/artifact-index.json`.

- Kernel: `535b649a134e2737b64e1f23254f12e89c2b7fde34f6b860a8233caa4da84eca`.
- Recovery: `f371a3d8814659611eb84992acbcad31f7eb14ef00327020f3e9bc77fea653f2`.
- EFI: `6cd53b6ea3f61d75181ddba8a58a70512a8962705aeef4e4b2a6bdfcf2695b22`.

Sorgenti congelati in `frozen-sources-index.json.gz`. Ultimo confronto prima della matrice sequenziale: nessuna variazione. M0 PASS dopo aggiornamento revisionato dell’inventario UI: soltanto posizione di riga della stringa `com.apple.ResourceFork`, nessun testo aggiunto/rimosso, 195 file / 2.718 letterali; pin storici non cambiati. Il primo tentativo M0 STALE è conservato, non trasformato in PASS.

## Image4: implementato e verificato

- Catena certificati con root Apple Extra Content Global Root CA – G1 indipendente dal ticket; RSA-2048/4096, SHA-384, firme e padding rigorosi, ruoli/estensioni critiche, validità UTC e policy esplicita.
- Root DER originale di 1.404 byte: SHA-256 `90816069386977fdd0877f76492fedc1a9437862cea0a37c9cd94071716c73b7`, estratta dal kernel Apple originale con hash pinned. Vendor OpenCore 1.0.8 e licenza BSD verificati separatamente; nessuna root fake/test accettata.
- Policy offline limitata a `j180dap-22G74`; ticket non personalizzato. Autenticazione contenuto, **non** secure boot del dispositivo, revoca online, identità del dispositivo o anti-rollback.
- Autenticazione dell’intero container raw tramite `caos` e dell’originale pacchetto `casy`, poi confronto UUID/root e audit completo metadati/dati APFS. Un hash dichiarato dalla stessa immagine non diventa da solo un’ancora fidata.
- Tre sorgenti simultaneamente frozen/pinned, stack privato, nessun dispositivo pubblicato e nessuna scrittura al corpus. Cache raw 4 × 64 KiB confinata alla vita dei tre pin; fill fallito invalidato. Non si memorizzano hash attesi o risultati della validazione nella cache raw.

### Host

PASS parser/mutazioni/troncamenti, ruoli/date/policy, differenziale indipendente OpenSSL/hashlib e quattro runtime O1/O2 × UBSan-stack reale/ASan-stack ordinario. Ogni runtime esegue il manifest autentico, il binding `caos/casy` e l’audit reale di **2.001 segmenti / 21.069.824 byte**, più rifiuto writer, I/O/tamper, primi 18 fallimenti di allocazione del wrapper, cleanup dei pin/allocazioni/device.

Gli oggetti codec upstream restano il build freestanding pinned, non si attribuisce loro strumentazione ASan non eseguita. ASan non certifica il cambio stack assembly.

### Fallimento guest e correzione algoritmica

Il primo guest live sulla ISO `4ecb87b3…` ha rifiutato correttamente ticket/sigillo corrotti ma **è fallito per timeout a 900 secondi sul positivo autentico**. Ricevute `image4-live-timeout.json` e relativo log. Il limite non è stato aumentato.

L’audit ricercava il proprietario decmpfs riscorrendo tutto l’albero FS per ogni record hash/fext. Ora una sola traversata autenticata costruisce un indice locale dei soli stream compressi, con pagine packed espandibili e bucket senza cap sul numero di stream. Owner/encoded length conflittuali vengono rifiutati; OOM fallisce senza report parziale e libera tutte le pagine. L’indice non sopravvive all’audit e non sostituisce alcuna verifica hash/firma/dati.

Prove della correzione:

- O1/O2 ASan+UBSan: 4.097 stream, crescita delle pagine, collisioni, merge same-owner, conflitti e **ogni allocazione di pagina** fallita a turno, zero leak.
- Regressione seal/Fusion strutturale completa PASS; conserva esplicitamente il limite «non corpus Fusion autentico».
- Differenziale sul corpus autentico: **3.350 query**, tutti i 2.001 segmenti hash, ogni owner indicizzato e uno stream assente; campi semantici identici al vecchio resolver full-tree, zero leak. Build indice: 9.612 callback di lettura, 33 allocazioni. Non è una misura di latenza.
- Runtime autentico: 1.818.681 letture nel primo bridge → 100.218 con cache raw → 39.357 con indice; questi conteggi comprendono il workload del test, non sono uno speedup guest.

### Live corrente: PASS circoscritto

Sulla ISO corrente `6137873e…`, `image4-live-index.json` registra exit riuscita e 9 comandi:

1. Ticket alterato rifiutato.
2. Sigillo alterato rifiutato.
3. Nessuna immagine collegata.
4. Ticket/payload/sigillo autentici: verifica completa, contatori esatti 2.001 / 21.069.824 letti dal medesimo output fresco.
5. Nessun dispositivo immagine pubblicato dopo la verifica.
6. Smontaggio della sorgente riuscito.
7. Rimontaggio riuscito.
8. SHA-256 del ticket originale corretto.
9. Spegnimento riuscito.

SHA completo del backing prima/dopo identico. Input da tastiera retail invariata e risultati da pixel reali, senza servizi iniettati o ispezione della memoria guest. **Ora PASS in tutte e tre le modalità sulla stessa ISO:** live 636,714424 s; installata 545,201526 s; Recovery interna 650,768233 s. Ogni modalità esegue i propri nove comandi, contatori esatti e hash backing prima/dopo; installata e Recovery avviano senza ISO dal target realmente installato. Tempi di singole verifiche complete: successo funzionale, non buona reattività né misura p95.

## ADC/zlib e PERF-01

La correzione ForeignFs raccoglie i run fisici solo mentre la sorgente è immutabile e limita a 64 KiB anche il primo chunk, compresi cluster exFAT da 128 KiB. FAT extent/fragment/cycle/fault ed exFAT NoFatChain/valid-tail passano O1/O2 sanitizer. Riduzione dei callback non equivale automaticamente a minore latenza.

Il nuovo benchmark supplementare usa il **manager reale**: ImageCache + ImageSource + `image8_read` + `decoded_read`, ISO con dieci run compressi (due distinti per codec), confronti posizionali con oracle indipendente. PASS 25 campioni O2, 5 UBSan sullo stack reale, 5 ASan sullo stack ordinario; warm senza ulteriori letture backing, switch fra identità run reali, random/rewind, OOM read/retry, EOF e detach senza leak. Misura CPU host e byte/allocazioni richieste dal dominio calloc del test, **non** RSS/RAM fisica o tempi guest. Il vecchio benchmark close/open è mantenuto come modello e non spacciato per questo test.

Una precedente misura guest di 25 campioni ha passato cinque codec × n5, hash integrale e backing invariato, ma appartiene alla ISO `4ecb87b3…`, **non** alla ISO corrente. ADC attach mediana 1,399198 s; zlib 1,369150 s. Non costituisce confronto baseline/current conclusivo.

I vecchi dieci campioni baseline sovrapposti a compilazioni restano diagnostica contaminata; il loro stato interrotto/fallito non è cambiato. **Nessun rapporto di speedup viene calcolato da essi.** La nuova sequenza misura baseline ADC/zlib n5, poi gli stessi n5 sulla ISO corrente, senza altri carichi pesanti. n5 p95 nearest-rank = massimo, non stima robusta delle code; tempi Enter→pixel includono QMP/cattura/matching e non la digitazione.

### Confronto isolato ora completato: PASS

Ricevuta `codec-isolated-comparison.json`, con entrambi i run originali PASS, cinque campioni per codec per build; configurazione VM, fixture e payload identici, backing invariato in ciascun run. Nessun altro build/test/VM concorrente nelle due fasi di misura.

| Codec / operazione | Mediana baseline | Mediana ISO corrente | Rapporto mediane prima/dopo |
|---|---:|---:|---:|
| ADC attach | 26,632488 s | 1,422399 s | 18,72× |
| ADC prima lettura/hash integrale | 5,851249 s | 0,889463 s | 6,58× |
| ADC seconda lettura/hash integrale | 7,770257 s | 0,897196 s | 8,66× |
| zlib attach | 33,934681 s | 1,364805 s | 24,86× |
| zlib prima lettura/hash integrale | 4,437765 s | 0,899467 s | 4,93× |
| zlib seconda lettura/hash integrale | 5,586091 s | 0,887612 s | 6,29× |

Tempi host Enter→pixel, non decoder CPU puro né hardware. Due build complete diverse anche per l’integrazione Image4: non si afferma un confronto ISO con una sola riga diversa. Ordine baseline→corrente, non randomizzato. I massimi/p95 n5 sono conservati nella ricevuta; n5 non è una misura robusta della coda. I campioni storici contaminati non entrano in questi rapporti.

## Matrice corrente e lavoro ancora aperto

`evidence-m8-image4-auth/sequential-status.json` viene aggiornato dall’esecuzione realmente avviata. Ordine seriale, massimo un guest:

1. **PASS completato:** regressione host unica 61/61 suite in 2.724,675 s, sorgenti invariate. Non sono i 61 gate di accettazione; questa regressione non viene rifatta.
2. **PASS completato:** ADC/zlib baseline isolata n5.
3. **PASS completato:** ADC/zlib n5 sull’artefatto corrente.
4. **PASS completato:** installazione GUI reale 512 B, boot installato, Recovery interna/reinstallazione e boot successivo, cinque controlli, target mai formattato dal host.
5. **PASS completato:** Image4 installata e Recovery sulla medesima ISO; la prima sequenza è terminata exit 0 con tutti i sei stage PASS e sorgenti invariate.
6. **PASS aggiuntivo:** vera installazione GUI su namespace NVMe nativo 4Kn, quattro boot VM, boot installato e Recovery interna/reinstallazione con hash dati invariato. Ricevuta `vm-residual/native4k-install.json`.
7. **PASS aggiuntivo:** gate UI/backup scalabile sul fixture 512 B già installato: cinque boot VM, sei controlli — TextEdit 128 KiB con hash esatto, Finder/file chooser fino a file1099, ventesimo snapshot nella timeline, backup dalla Recovery, modifica/ripristino e cold boot con account/file/snapshot corretti. Lo stress metadati è host-appended dichiarato, non finta creazione guest. Ricevuta `vm-residual/backup-ui.json`.
8. **PASS aggiuntivi:** chooser roundtrip fresco e cataloghi Utility Disco/Finder. Il primo tentativo cataloghi è fallito PRIMA del boot perché richiedeva due snapshot iniziali e condivideva il fixture già stressato dal backup. Fallimento conservato in `vm-residual/attempts/catalogue-001/`, non cancellato. Corretto l’isolamento su clone privato dell’installazione esistente, riportato all’originale snapshot `installer-guest` e ai due snapshot iniziali; disco sorgente byte-identico prima/dopo. Nessun nuovo install, formato o account: il caso cataloghi originario, con tutti gli assert invariati, è poi PASS. Native4Kn, backup e chooser sono stati riusati tramite firma, non rieseguiti.
9. **PASS trasferimenti Finder:** undici controlli completi, inclusi copia/taglia/spostamento e drag reali, collisioni non distruttive, path quotato nel Terminale, clipboard senza esecuzione automatica, pulizia al blocco sessione e persistenza dopo cold boot. Con backup, chooser e cataloghi ora tutti PASS integralmente, UI-05 è accettato; il precedente fallimento fixture resta visibile.
10. **In corso:** export dei volumi, poi paginazione/fault/formati/USB. Seguono solo gli scenari ancora privi di ricevuta valida. Ripristinato esclusivamente il bit eseguibile di `tools/run-qemu.sh` richiesto dal launcher originale export; contenuto SHA-256 invariato, nessuna nuova ISO o modifica degli assert. Ricevuta `launcher-executable-mode.json`.

Gli esiti non ancora completati sono RUNNING/NOT RUN, non PASS. Il runner preserva i fallimenti e copia le ricevute nel workspace ad ogni fine fase. Sorgenti e media originali non vengono modificati durante la sequenza.

Restano vincolanti anche i residui precedenti: CONTAINER-12 aperto, NTFS-04 parziale, corpus Fusion autentico mancante, varianti trasporto/settore/UP-SMP e UI/installazione/backup non rieseguite sul medesimo artefatto, gate reattività, rebuild riproducibile, verifica completa matrice. Hardware fisico rimane separato e non certificato. Il successo del solo Image4 non risolve questi residui.

Build completata con warning: la build precedente ne aveva 118, nessuno nei nuovi file Image4/RSA/SHA384; non si afferma zero-warning. La nuova build ha il proprio log integrale compresso. Ultima misura workspace: 80.588.124 byte / 4.057 file, sotto 128.000.000 byte; corpus e dischi VM esterni esclusi dalla persistenza.

## Avanzamento residui — export, paginazione e Recovery ottica

- Export completo **PASS** in488,362s totali, budget240s per singolo export invariato: Terminale e Utility Disco creano due nuove partizioni exFAT; cinque controlli strutturali indipendenti e hash integrali delle regioni sorgente/preesistente invariati. Il controllo NTFS è ntfsresize, non chkdsk Windows. INSTALL-03 chiuso.
- Paginazione corrente **PASS**: cinque campioni warm della pagina18 per Finder e chooser. Finder mediana0,3277s, p95/max0,3290s; chooser mediana0,3446s, p95/max0,3477s. TCG512MiB/SMP2/NVMe, click→bitmap inclusi QMP/cattura/matching. n5 dà p95=max, non una stima robusta. Il JSON dettagliato dello script è stato sovrascritto dalla ricevuta adattatore per collisione del percorso di output: campioni recuperati esattamente dal log; valori numerici della prima traversata indisponibili. Limite documentato in `pagination-current-n5-measurements.json`, nessuna ripetizione del test già passato e nessun confronto baseline inventato. PERF-02/03 rimangono parziali.
- Recovery ottica senza installazione **PASS**: cursore reale verificato, destinazione disabilitata e guida corretta al desktop live, metadata/confini GPT Windows invariati. Con le prove512/native4Kn già PASS, INSTALL-01 è chiuso.
- In corso: mount8_guest; poi gli altri scenari UI/fault/formati/USB, ancora senza esito anticipato. Totale aggiornato18/61,43non chiusi.

### UI visiva completata e ripresa fault

Appearance8, MC optics e priority8 completi **PASS**. Riconciliati con foundation/appearance/mc-optics host correnti (UTF8, endpoint animazioni,17 cursori/hotspot, Dock/scena destinazione), chiudono UI-03 e UI-04. UI-01 e UI-02 rimangono parziali: il PASS mount8 non dimostra da solo quattro larghezze toolbar né eject USB device-wide/busy/flush.

Il primo native-fault-nvme si è fermato **prima del boot**: nm non trova simboli in kernel.elf correttamente stripped. Fallimento conservato in `vm-residual/attempts/native-fault-nvme-001/`. Il kernel.debug della stessa build, passato a `objcopy --strip-all`, produce esattamente SHA256535b649a… del kernel distribuito: corretto solo il riferimento ai simboli per i probe fault/USB/fs_gate. Nessun rebuild o modifica prodotto/assert. Ripresa `gate-residui-ripresa-dai-fault-c-3232c408`, tutti i precedenti PASS riusati per firma; attivo native-fault-nvme.

### Driver nativi: entrambi fault VM PASS

Dopo correzione del solo riferimento simboli, **NVMe e AHCI completi PASS** su UP: input Spotlight reale durante attesa DMA/gate mantenuto, timeout restituito con backend ancora limitato, nessuna immagine pubblicata e sorgente intera SHA invariata. NVMe input→pixel0,317s, deadline30,765s (singoli campioni funzionali, non p95). Con gli attuali test host trasporto/queue/CID/wrap/4Kn/lateDMA/no-retry, DRIVER-01 è chiuso. Totale **18/61**,43non chiusi. Ora USB-fault-xhci in esecuzione; successive prove ancora non certificate.

### USB fault: quattro scenari completi PASS

xHCI ed EHCI passano entrambi timeout su backend ritardato6s e Ctrl-C con mailbox attiva seguito da `device_del` reale. Input HID visibile durante attesa su UP; richieste drenate, gate rilasciato, generazione avanzata dopo rimozione, nessuna immagine pubblicata; backend senza scritture/errori e SHA sorgente intera invariata. Con i test host correnti executor/BOT/SCSI/HCD (owner,bounce128KiB,capacity16,4Kn,STALL/reset,IF e cleanup), chiusi USB-01 e USB-03. Non equivale alla matrice USB-02 né a USB-04 fisico.

**Conteggio corrente20/61;41ancora non chiusi.** Attivo `fs-gate-1-None`, poi le altre varianti UP/SMP/native/USB e i formati. Le precedenti sezioni descrivono il conteggio al relativo checkpoint.

### Riconciliazione automatica conservativa

Nuovi gate con tutte le ricevute complete: APPLE-06, APPLE-07. Totale aggiornato **22/61**; criteri e hash delle prove nella matrice corrente. Nessun test ripetuto, nessun gate pendente contato come PASS.

### Esecuzione autonoma dei residui

Completati tutti i6 scenari concorrenza UP/SMP × NVMe/xHCI/EHCI e tutti i3 scenari HFS avanzato live/installato/Recovery interna. APPLE-06 e APPLE-07 accettati: **22/61**,39non chiusi. APFS avanzato in corso. LIFE-03 resta parziale finché non passa anche la race lock/unlock con continuation morente.

Attivi revisore conservativo automatico su eventi inotify (nessun polling/guest supplementare) e guardia seriale. Il revisore chiude solo criteri pre-revisionati con ricevute complete/ISO/script/backing/host verificati. La guardia non cambia assert o prodotto e si ferma su errori sconosciuti; riconosce solo il difetto noto del wrapper USB che tratta SystemExit(0) come errore. Il relativo caso viene riusato solo se risultati finali, hash payload, fsck, guards e hash backing provano già il PASS originale; tentativo fallito preservato. Per i successivi casi USB manca-solo viene usato un adattatore versionato, lasciando valide le firme precedenti.

Preparati4 scenari aggiuntivi per la prossima ripresa seriale: due race reali lock/drain/unlock su UP/SMP, i soli tre codec correnti ancora senza n5 (ADC/zlib NON ripetuti), cinque ripetizioni UI correnti con output separato dalla ricevuta adattatore. Non sono PASS anticipati. Nessuna seconda VM, compilazione prodotto o benchmark concorrente. Il confronto baseline UI resta separato.

### Riconciliazione automatica conservativa

Nuovi gate con tutte le ricevute complete: APPLE-11, APPLE-12. Totale aggiornato **24/61**; criteri e hash delle prove nella matrice corrente. Nessun test ripetuto, nessun gate pendente contato come PASS.

### Riconciliazione automatica conservativa

Nuovi gate con tutte le ricevute complete: LIFE-03. Totale aggiornato **25/61**; criteri e hash delle prove nella matrice corrente. Nessun test ripetuto, nessun gate pendente contato come PASS.

### Riconciliazione automatica conservativa

Nuovi gate con tutte le ricevute complete: CONTAINER-10. Totale aggiornato **26/61**; criteri e hash delle prove nella matrice corrente. Nessun test ripetuto, nessun gate pendente contato come PASS.

### Riconciliazione automatica conservativa

Nuovi gate con tutte le ricevute complete: CONTAINER-09. Totale aggiornato **27/61**; criteri e hash delle prove nella matrice corrente. Nessun test ripetuto, nessun gate pendente contato come PASS.

### Riconciliazione automatica conservativa

Nuovi gate con tutte le ricevute complete: CONTAINER-04. Totale aggiornato **28/61**; criteri e hash delle prove nella matrice corrente. Nessun test ripetuto, nessun gate pendente contato come PASS.

### Matrice USB corrente in live/installato/Recovery

**USB-02 accettato come criterio software** dopo 48 ricevute VM della ISO corrente (hash pinned): 16 combinazioni controller x filesystem x settore-logico, ciascuna in live, clone installato e Recovery ottica; ogni modalità ha boot iniziale di scrittura/remount e secondo cold boot. Ogni prova verifica il block-size QOM, copia esatta di 65.537 byte (`42d26e0c…`), guardia fuori partizione, hash del backing modificato ma stabile e verifica del filesystem. FAT32 usa `fsck.fat`, exFAT `exfatprogs`, TMCFS2 il reader/verificatore nativo. Per NTFS, `ntfscat` + `ntfsfix -n` sono dichiaratamente controlli limitati, **non** `chkdsk` né certificazione NTFS completa. I wrapper Recovery terminarono con `SystemExit(0)` atteso: la guardia ha validato i risultati finali completi, conservato la ricevuta FAIL dell'adapter originario e riusato gli esiti senza riavviare alcun guest.

Ciò non chiude USB-04: nessun controller/media fisico, power-loss, late-DMA, timing reale o hardware è stato provato. USB-02 non equivale a USB-04. Ricevute dettagliate: `evidence-m8-image4-auth/usb02-current-three-mode-matrix.json`; riepilogo corrente **29/61**, 32 non chiusi. Nessuna modifica a sorgenti prodotto o ISO.
