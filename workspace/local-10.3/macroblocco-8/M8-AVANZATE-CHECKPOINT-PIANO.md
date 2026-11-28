# M8 — checkpoint Git, piano completo e prime varianti avanzate

> **Rapporto storico del primo pacchetto.** Aggiornamento successivo: [M8-NTFS-NAMESPACE-PUSH.md](M8-NTFS-NAMESPACE-PUSH.md). Il bundle persistente completo è stato sostituito da un delta verificato da 763.124 byte, dipendente dal parent pubblico esatto; push tentato ma bloccato dalle credenziali mancanti. Il supporto NTFS non è più soltanto reader privato nei percorsi pubblici e guest ora provati. I PASS e gli hash sotto rimangono riferiti al loro artefatto, non alla nuova ISO.

**M8 resta aperto. Nessuna release 10.3 o video finale pubblicati.** Questo aggiornamento segue la nuova richiesta: prima commit, lettura di tutti gli MD e piano, poi varianti Apple/container/NTFS e test completo; soltanto dopo, video su Drive e pubblicazione 10.3 con commit finale.

## 1. Commit eseguito prima delle nuove modifiche

- Commit locale: **`503ce8e3a7e5d5147119b20ea759803ff66016fd`**.
- Parent reale: `558d813d4481449344a5d5c84b71212b35605f8a`, letto dal repository `ESPNex/tinymacOS` su GitHub.
- Messaggio: `WIP M8: checkpoint verified Apple DMGs, export batching and integrated storage gates`.
- Include lo stato sorgenti/evidenze M8 precedente a questo nuovo pacchetto e la rimozione degli screenshot già autorizzata. Non include upload personali o credenziali.
- Recuperati dal parent i bit executable persi nella copia di workspace. Nessuna cronologia inventata con `git init` sopra i soli sorgenti.
- Bundle privato persistente: `private-backup/git-history/m8-checkpoint.bundle`, 34.899.286 byte, SHA256 `4c37db4972e1554c9bfe6ea9dca693429475a7a67008e0f8e2bf16a15c6abe65`.
- Ripristino in un secondo repository e `git fsck --full`: **PASS**; tip ricostruito identico.

Il nuovo bundle è shallow al parent `558d813…`, non contiene tutta la storia antecedente. I backup storici Drive documentati restano separati. Boundary e istruzioni di ripristino sono nella ricevuta `evidence-m8-advanced/checkpoint-commit.json`.

**Questo commit è locale, non pushato.** Le modifiche avanzate descritte sotto sono successive al commit e non vengono falsamente attribuite a quel SHA. Il commit/push finale della 10.3 resta successivo all'accettazione completa.

## 2. Tutti gli Markdown e piano completo

Riletti i **17 Markdown iniziali**, ricorsivamente: 235.779 byte e 1.806 righe. Paragrafi identici consultati una volta, senza rimuoverli dagli originali. Inventario con SHA, dimensioni e righe conservato.

Piano operativo: **[PIANO-TEST-COMPLETO-10.3.md](PIANO-TEST-COMPLETO-10.3.md)**.

- **61 gate** di accettazione, con requisito, esecuzione prevista e criterio di uscita.
- **324 riferimenti per riga** ai residui/limiti/test della documentazione originale, con categorie di tracciabilità. Non sono 324 difetti correnti: le implementazioni successive superano solo il proprio perimetro storico.
- Matrice JSON aggiornabile, distinzione host/guest/hardware e soglie progettuali prestazionali esplicite.
- Inclusi grafica, Spotlight/scorciatoie, USB canonico, mount/sidebar/eject/drag, immagini e codec, Apple avanzato, NTFS, lifetime/fault/sessione, installazione/Recovery/backup/export, performance, versione e consegna.

Nessun residuo sealed/Fusion/snapshot/firmlink, journal HFS, AppleDouble o NTFS è stato cancellato per rendere il piano nominalmente verde.

## 3. Contenitori: MacBinary I e regressione II/III

Produzione modificata in `storage/image8.c`:

- Aggiunta lettura di **MacBinary I Disk Copy**, con identificazione `dImg/dCpy`, validazione dei byte riservati, geometria e padding dei fork, vero parsing della resource map `bcem` e decodifica NDIF stored/zero/ADC.
- MacBinary I non ha CRC di header: `verify` continua correttamente a dichiarare l'assenza di una verifica d'integrità supportata. Non è autenticazione.
- Nessun downgrade di un header II/III con CRC errato al percorso I; per II/III controllati versione/minimum-version e CRC16.
- Nuove fixture I, III e II con secondary header non vuoto, più reserved/bounds/map corrotti e CRC moderno errato. Fixture autoriali indipendenti dal parser, non un corpus storico autentico MacBinary.

**96 casi manager host PASS**, nelle modalità UBSan con stack sorgente reale e ASan su stack host. Inclusi parser/reader/filesystem, attach/verify/detach, pin/writer/busy, I/O/registry/OOM e pulizia completa. Sono 20 esecuzioni in più delle 76 del precedente manager.

Nuova build completa app/kernel/Recovery/EFI: **exit 0, 118 warning**, non warning-free.

ISO sperimentale, ancora 10.2.6:

`b8acc347fd4f8a3fb82a57770978871e6dce20fe3f8475a43d0a7dd999f29cd1`

**Live e Recovery ottica: PASS, 28 comandi per modalità** sulla stessa nuova ISO. Quattro contenitori validi aperti realmente, contenuto `proof.txt` letto, unmount della sorgente pinnata rifiutato, verify onesto e detach. Quattro contenitori corrotti rifiutati senza immagini residue. Terminale ripulito prima dei comandi, input USB virtuale reale e osservazione framebuffer, nessun servizio diagnostico iniettato. Hash dell'intero backing invariato prima/dopo in entrambe le modalità.

Questo non è un nuovo test installato/Recovery interna e non certifica tutte le varianti MacBinary/NDIF reali.

## 4. NTFS: stream nominati nel reader privato RO

Produzione modificata in `storage/foreignfs.c` e `include/foreignfs.h`:

- Selettori espliciti `file:stream` e `file:stream:$DATA`; `file::$DATA` mantiene la distinzione dal dato senza nome.
- Selezione tramite **nome completo dell'attributo**, non soltanto instance ID: un'estensione con nome diverso è rifiutata.
- Residenti, non residenti, DATA distribuiti tramite ATTRIBUTE_LIST, sparse/initialized tail e LZNT1; il nome selezionato viaggia nel nodo e non viene perso nelle letture posizionali successive.
- UTF-16 on-disk validato e confronto UTF-8 esatto, con nomi Unicode, senza troncamento. Tipo diverso da `$DATA`, nome malformato o stream assente non ripiegano sul contenuto senza nome.
- `FvNode` è una struttura privata del reader, non `Dirent` pubblico né un formato persistente. ABI utenti e limite nativo persistente di 47 byte non sono stati alterati da questo intervento.

**Test O1/O2 ASan+UBSan PASS** sulle fixture MFT ordinaria e frammentata: stream residente da 6.000 byte, Unicode, non residente, listato su più record e compresso. Confronto di tutti i byte, rewind/tail/EOF, sweep OOM separati per lookup/read, errori I/O, nome oltre bounds, UTF-16 invalido, nome dell'estensione errato e assenza di leak.

In aggiunta, **sei esecuzioni PASS su volume prodotto da strumenti indipendenti**: mkntfs/ntfscp, estrazione di riferimento ntfscat, confronto integrale del reader originale con stream residente e stream Unicode non residente da 131.101 byte, oltre al dato senza nome. Disco aperto O_RDONLY e SHA invariato. Questo nuovo test è incluso nel runner host ampio, che passa da 52 a **53 suite**. La matrice unica aggiornata è stata poi eseguita integralmente: **53/53 PASS**, exit 0, nessuna modifica ai sorgenti durante l'esecuzione.

### Confine importante, ancora aperto

Il supporto aggiunto riguarda il **reader privato RO**. Il bridge libntfs della namespace comune usa ancora `AT_UNNAMED`; il preflight/open/stat pubblico di ImageSource non è ancora accettato per ADS. Quindi **non viene dichiarato funzionante `hdiutil attach file:stream` dal Terminale/Finder**. Nessun supporto scrittura ADS, nessuna equivalenza universale alle regole Windows/case folding. Restano ulteriori combinazioni di liste/stream/corpus.

## 5. Regressioni e integrità

Dieci passaggi influenzati, tutti **exit 0** in una sola sequenza:

1. NTFS avanzato e nuovi stream.
2. Parser/CRC immagini.
3. Carrier/funzioni Apple.
4. Volumi Apple.
5. Cache foreign.
6. Namespace estesa.
7. ForeignFs RW/export e fsck indipendenti.
8. Lifetime sorgenti FS2/snapshot/manager.
9. M0.
10. Build completa.

Fingerprint dei sorgenti prima/dopo questa sequenza: **nessuna modifica**. Produzione ulteriormente confrontata dopo i due guest: invariata rispetto alla sequenza/build. I nuovi script di test e l'inserimento della suite indipendente nel runner sono successivi alla build e non ne cambiano il codice di produzione.

Eseguita successivamente anche **l'intera matrice host delle 53 suite implementate**: **53/53 PASS**, processo exit 0, 2.500,593 secondi totali delle suite (circa 41 min 41 s). Inclusi i nuovi stream indipendenti, manager da 96 casi, installazione/partizioni/4Kn, FS2, USB canonico e ritiro legacy. Confronto fingerprint prima/dopo: lista cambiamenti vuota. Log compressi e risultati individuali con hash in `evidence-m8-advanced/broad-host/`. Questo è il verde della regressione host implementata, **non il verde finale M8**: le funzioni non implementate e i gate guest/prestazionali rimangono aperti.

Ripetuto il corpus Apple originale SF-Mono/NY nei due modi host: **quattro PASS**, payload pkg integralmente identici all'estrazione 7-Zip. I vecchi PASS guest dei DMG Apple non sono automaticamente attribuiti alla nuova ISO.

M0: **562 byte-locked + 6 estensioni storage già revisionate**, pin input e hash storici invariati. Inventario generato rivisto: 185 file / 2.693 letterali. Nuove stringhe di formato/selettore, non testi promozionali. Nessun handler tastiera/mouse/HID modificato.

Audit frame individuali attuali: `fv_lookup` 2.192 byte, `image_source_open` 5.376 byte. Le letture ImageSource dispongono di uno stack dedicato da 64 KiB; lo stack syscall resta da 16 KiB e questi frame di apertura non dimostrano da soli il margine dell'intera call-chain. Non sono watermark runtime né misure IRQ.

## 6. Prossimi blocchi e consegna subordinata

1. Collegare gli stream NTFS alla namespace/open/stat pubblica e testare il vero percorso ImageSource, preservando write freeze, pin e protezioni.
2. Pairing AppleDouble/resource fork esterno con lifetime di entrambi i file; descrittori distribuiti nei set e altre varianti NDIF/naming.
3. Apple avanzato: journal HFS coerente RO/alias, APFS sealed/fext, Fusion, snapshot veri e firmlink con corpus indipendente. Non sono stati implementati da questo pacchetto.
4. Integrare e validare l'ottimizzazione paginazione, poi costi iniziali/seek/revalidazione e misure. Il prototipo precedente resta fuori produzione.
5. Matrice finale completa della stessa ISO, inclusi installato, Recovery interna, USB/filesystem/4Kn/fault/sessione/grafica e gate chooser completo senza timeout.
6. Solo dopo: versione 10.3 reale, ricompilazione/accettazione dell'artefatto versionato, commit/push finale, backup indipendente, video italiano M8 su Drive e upload ISO/checksum/note. Accettazione fisica distinta e mai inventata.

Evidenze correnti non-image in `evidence-m8-advanced/manifest.json`. Nessuna ISO, fixture Apple/font/pkg, screenshot, credenziale o disco guest redistribuito nelle evidenze.
