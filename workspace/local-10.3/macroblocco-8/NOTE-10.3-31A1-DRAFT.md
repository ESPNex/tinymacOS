# tinymacOS 10.3 / 31A1 — note candidate della release

> **BOZZA — NON PUBBLICABILE.** Sintesi preparata dopo la revisione documentale dei macroblocchi 1–8. I risultati M1–M7 sono quelli dei rispettivi checkpoint; gran parte delle prove M8 appartiene a ISO sperimentali precedenti (spesso 10.2.6) e non certifica automaticamente la candidata 10.3/31A1. La matrix fresca 10.3 è incompleta e l’ISO BIOS+UEFI non è stata avviata.

## In breve

La candidata **10.3 / build 31A1** raccoglie il lavoro locale su installazione e Recovery, TMCFS2, desktop, applicazioni e localizzazione italiana, interazione con dischi e supporti, cursori e gestione di immagini e filesystem Apple/NTFS. L’artefatto richiesto per la distribuzione è **una ISO ottica BIOS + UEFI**, non un’immagine USB-DD ibrida. Safari/WebKit non è incluso.

## Funzionalità sviluppate nei macroblocchi

I risultati sotto descrivono implementazioni e prove documentate nei checkpoint M1–M8. Sono test locali host/QEMU, se così indicato nei rapporti; non implicano certificazione hardware né attestano da soli che ogni relativo gate sia stato ripetuto sull’ISO 31A1.

### Installazione, account e dischi — M1–M2

- La home dell’account può assumere il nome effettivo dell’utente; nei test documentati Finder e Terminale mostrano percorsi coerenti. Installazione, Recovery e reinstallazione conservativa hanno verificato account, documenti e snapshot preservati.
- L’installazione gestisce GPT, spazio non allocato e dischi grandi, inclusi scenari QEMU 4Kn. L’installer promuove OpenCore nelle variabili EFI quando la verifica riesce; Utility EFI permette di ripristinare l’ordine di avvio. I rapporti dichiarano esplicitamente che le prove non sostituiscono un test su firmware fisico o Windows reale.
- **TMCFS2 è l’unico filesystem nativo supportato.** Il filesystem di prima generazione è stato rimosso: i vecchi volumi non vengono migrati, modificati o trattati come spazio libero.
- Utility Disco e Finder gestiscono snapshot nativi come viste congelate in sola lettura e volumi FAT32, exFAT e NTFS scrivibili. La copia tra filesystem verifica i dati prima di rimuovere la sorgente.
- L’esportazione exFAT crea una **nuova partizione** dopo preflight e conferma; non converte né formatta una partizione preesistente. Il ridimensionamento TMCFS2 non è implementato e viene rifiutato senza scritture.

### Grafica, desktop e input — M3–M4, M7

- Animazioni aggiornate sul tempo trascorso, riuso di superfici e ottimizzazioni del vetro; le misure riportate sono confronti locali QEMU/input-to-frame, non FPS o benchmark GPU fisici.
- Mission Control e Dock hanno corretto il replay di fondali precedenti e le rifrazioni congelate nelle miniature; i rapporti attestano confronti pixel per pixel nei casi provati.
- Per tastiere italiane Windows: Win corrisponde a Command, Ctrl resta Control e Alt sinistro a Option; AltGr resta distinto. Il desktop supporta posizionamento libero delle icone, preferenze per utente e trascinamento nei percorsi verificati.
- Sono stati integrati 15 cursori CUR e 2 ANI forniti, con hotspot e animazione. Il parser ha limiti dichiarati e rifiuta varianti non supportate; non è supporto universale a ogni codifica CUR/ANI.
- TextEdit, Note e Memo usano il font proporzionale di sistema per wrapping, caret e hit-testing; Terminale e campi tecnici restano monospace. Resize delle finestre e inserimento UTF‑8 sono verificati nei perimetri descritti.

### Applicazioni e localizzazione — M5–M6

- Monitoraggio Attività usa contatori reali del kernel per CPU e RAM; campioni mancanti o incoerenti sono mostrati come indisponibili, non come zero inventato. Le percentuali CPU sono normalizzate sui core e sono campioni temporali, non frequenza o consumo elettrico.
- TextEdit migliora wrapping, caret e scorrimento; la cronologia della Calcolatrice conserva la geometria verificata.
- Terminologia italiana uniformata in setup, Recovery e applicazioni. Le capacità per l’utente usano unità decimali SI; byte, settori e diagnostica restano esatti.

### Immagini, storage e filesystem — M8, avanzamento a checkpoint

M8 ha prodotto implementazioni e prove di componente per un insieme ampio di funzioni, ma **non è stato dichiarato completato**. I rapporti M8 distinguono parser, decodifica del contenitore, navigazione reale del filesystem e stato di accettazione. Fra i risultati documentati su checkpoint separati:

- Sorgenti immagine RAW/IMG/ISO/UDIF con lettura a blocchi e sorgenti pinned/frozen; codec e varianti verificati includono ADC, zlib, bzip2, LZFSE e XZ/LZMA2 nei casi riportati. Sono stati collaudati rollback, bounds, checksum/CRC, OOM e lifetime. Questo non significa che ogni variante di DMG, segmento o NDIF sia supportata.
- Reader HFS/HFS+ con journal read-only e Finder AliasRecord v2; reader APFS con snapshot espliciti, alberi sealed/fext e firmlink nei perimetri testati; lettura Fusion read-only in checkpoint dedicati. Il rifiuto di un caso non implementato non equivale a supportarlo.
- È documentata una verifica Image4 limitata a policy offline e corpus/macOS specifici: non è secure boot del dispositivo, non verifica revoca online, identità del dispositivo o anti-rollback e non va descritta come autenticazione universale Apple.
- NTFS: selezione di stream nominati in lettura nei percorsi provati, inclusi bootstrap e liste di attributi multi-record; le scritture attraverso ADS restano rifiutate. I corpus e i limiti sono specifici ai rapporti.
- USB storage BOT/SCSI sul percorso canonico EHCI/xHCI, con prove QEMU di filesystem/settori e fault in checkpoint M8. QEMU non certifica USB fisico, USB 3.1/SuperSpeedPlus o ogni combinazione hardware.
- Paginazione, lifetime, cache e contesa sono state misurate e corrette in specifici checkpoint; i tempi TCG includono i limiti del banco e non sono prestazioni hardware. Le campagne M8 conservano tentativi falliti/interrotti e ricevute di retry distinti.

Questi risultati M8 **non vanno trasferiti automaticamente alla candidata 31A1**: molte ricevute hanno SHA di ISO sperimentali diverse. La nuova matrix 10.3 è stata fermata prima della fase guest.

## Artefatti e verifiche della candidata 31A1

- ISO UEFI di sviluppo: SHA-256 `cfa6bf46df88f9fb955868828b8e43d75a8d6ba428d11561f3edbf60ab940c3b`.
- ISO combinata BIOS+UEFI prevista per la distribuzione: 330.573.824 byte; SHA-256 `d251d6c934677c0383e6e018d21a810661fe0592365b42103b9bec5bf434e45e`. Il catalogo El Torito è stato ispezionato e mostra un entry BIOS e uno UEFI. **Il boot della specifica ISO duale non è stato provato** (`boot_tested: false`, `matrix_tested: false`).
- Sul candidato UEFI 10.3/31A1 risultano test guest mirati con ricevute: controllo UI M0 fresco e un job installato/contenitori. Sono prove circoscritte, non la matrix completa M8.
- Matrix fresca 10.3: **58/62 suite host PASS, 0 FAIL, 4 non avviate; 0 guest avviati**. La matrix è incompleta e non certifica la release. È distinta da FINAL‑02 storico, che resta interrotto e non va ripreso o sommato.

### Nota su `Ldsiz 0`

L’EFI.IMG è di 128 MiB e supera il limite del campo legacy El Torito (65.535 blocchi da 512 byte). Per questo xorriso riporta `Ldsiz 0`, valore previsto dalla convenzione per un’immagine EFI oltre quel limite. **Il valore non è, da solo, prova di un difetto.** Resta da verificare il boot BIOS e UEFI della stessa ISO combinata; l’avvio della ISO UEFI-only non sostituisce tale verifica.

## Limiti e stato della pubblicazione

- Nessuna certificazione su hardware fisico, Windows reale, GeForce/HDMI, periferiche USB universali o prestazioni native.
- Il supporto a formati, filesystem e varianti Apple è limitato ai casi dichiarati nei rapporti; non promettere compatibilità universale.
- ISO UEFI-only, ISO duale e ISO sperimentali M8 sono artefatti distinti. Non attribuire alla 10.3 stringhe interne o hash riferiti a 10.2.6/30C1; il build ID candidato è **31A1**.
- Nessun commit finale, tag, push o release è stato creato. Prima della pubblicazione, note, checksum e asset dovranno riferirsi allo stesso artefatto approvato e hash SHA-256.

**Esito editoriale:** descrizione aggiornata sulle evidenze censite M1–M8. **Esito release: NO‑GO**, in attesa di nuova autorizzazione e completamento dei gate previsti; non avviare guest o registrazioni post-matrix senza istruzioni esplicite.
