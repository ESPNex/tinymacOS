# Revisione local-10.3 — perimetro macroblocchi

Data: **2026-11-18**. Revisione limitata ai macroblocchi 1–8 sotto `workspace/local-10.3/`; non include `baseline`, `logs`, m0–m4, `revisione-foto` o l'albero sorgente.

## Audit file-level completato per le note

Per rispondere alla richiesta di coprire tutti i materiali, è stato eseguito un audit ricorsivo degli **2.797 file** M1–M8 (conteggi per blocco sotto). Ogni file è nel manifest `MACROBLOCKS-1-8-FILE-AUDIT-20261118.csv` con percorso, dimensione e SHA-256; testi e gzip sono stati decodificati e indicizzati, JSON/JSONL analizzati conservando esiti/stati distinti, log scanditi per singolo file e sorgenti/patch inventariate. Le immagini d'evidenza sono state ispezionate; l'archivio ZIP M1 è stato aperto e i suoi due testi e binario EFI controllati. La relazione per-file è `MACROBLOCKS-1-8-CONTENT-REVIEW-20261118.md`.

La lettura redazionale dei rapporti primari M1–M7 e delle revisioni M8 è stata confrontata con gli esiti e i limiti. Il conteggio di parole PASS e gli stati nei JSON restano **indici**, non gate: tentativi, checkpoint, ISO e scope sono separati. Il testo aggiornato della nota è stato copiato sia nella bozza persistente del workspace sia in `tinymacOS/docs/NOTE-10.3-31A1.md` nel checkout candidato. Questo completa la revisione documentale richiesta, non completa l'accettazione tecnica M8 né modifica le campagne.

## Quadro sintetico dai rapporti primari

| Blocco | Stato riportato nel documento primario | Esito da non sovrainterpretare |
|---|---|---|
| 1 | Chiuso su istruzione esplicita dell'utente | Accettazione fisica incompleta; Windows reale e GPU/HDMI non certificati |
| 2 | Implementazione e collaudi locali host/QEMU completati | Hardware fisico e Windows reale non collaudati; release/version bump non eseguiti in quel checkpoint |
| 3 | Prestazioni/grafica/animazioni completate localmente | Misure QEMU/input-to-frame, non FPS o certificazione GPU hardware |
| 4 | Desktop/input/scorciatoie completati localmente | Nessuna certificazione tastiere, touchscreen o Windows reali |
| 5 | Applicazioni di sistema completate localmente | Limiti di fixture e configurazione guest esplicitati nel rapporto |
| 6 | Localizzazione/testi/unità completati localmente | Inventario statico ≠ prova visiva di ogni stringa; nessuna certificazione hardware |
| 7 | Estensione autorizzata completata localmente | CUR/ANI fuori dalle varianti dichiarate non sono supportate; QEMU ≠ hardware |
| 8 | Macroblocco non completato; accettazione 10.3 aperta | Campagna fresca interrotta; nessun rilascio finale giustificato |

Documenti primari letti: macroblocchi 1–2 `STATO.md`, 3–6 `VERIFICA.md`, 7 `VERIFICA.md` e `PIANO.md`; in M8 i rapporti di gate, piani e sotto-blocchi indicizzati in `ISO-DESCRIPTION-EVIDENCE-INDEX-20261118.md`. I PASS dei blocchi precedenti sono checkpoint del loro artefatto/ambito: non dimostrano da soli che la nuova ISO 31A1 abbia superato i corrispondenti gate.

## Preparazione Git/release: forma storica osservata

Le release precedenti mantengono note versionate `docs/NOTE-<versione>.md`, talvolta con suffisso build, una readiness separata per release più articolate, release GitHub con tag descrittivi di canale e file di checksum. `docs/RELEASE-CHANNELS.md` dice che la 10.2.5 è stata classificata Pre-Release solo dopo i gate software finali; il suffisso del tag è convenzione editoriale e non prova di stabilità/hardware.

Perciò sono state aggiunte sul checkout candidato due bozze marcate **non pubblicabili/BLOCCATA**: `NOTE-10.3-31A1.md` e `RELEASE-READINESS-10.3-31A1.md`. Non è stato creato commit finale/tag/push/release: l'accettazione è incompleta e i test guest della nuova matrix non sono stati avviati. Il warning El Torito `Ldsiz 0` è atteso per l'EFI.IMG da 128 MiB; non è di per sé un difetto. La ISO dual-boot specifica però non è stata avviata e la ricevuta dichiara `boot_tested: false`.

## Modifiche al tree sorgente candidato

Il checkout in `/var/tmp/tmc-10.3-build-31A1/tinymacOS` è sul ramo `tinymacos-10.3-31A1`, HEAD iniziale `33fc1885ff81df9175351c667161892c594d6021`, stesso commit visto come `origin/main`. Durante la revisione risultavano 19 file modificati, principalmente version/build strings 10.3/31A1, riferimenti alla ISO 10.3 e test/manifest UI. Non sono stati committati.

Una correzione editoriale al banner README è stata apportata durante la preparazione, per puntare alle ricevute esistenti invece che a un file non trovato. È una modifica successiva alla ISO candidata identificata sopra; pertanto il prossimo pacchetto approvato dovrà rieseguire i controlli di diff/build pertinenti e legare note, sorgenti e ISO allo stesso stato/versione. Non usare lo SHA candidato come prova di un rilascio costruito dal tree dopo questa revisione.

## Pulizia prudente

Dentro il solo macroblocco 8 è stato rimosso `__pycache__/`, con tre file `.pyc` rigenerabili, **63.977 byte** totali. Hash e percorsi sono registrati in `workspace-cleanup-20261118.json`. Nessun log, ricevuta, report, fixture o archivio di evidenze è stato eliminato. Le altre directory evidence restano usate dai rapporti e sono conservate; non è stata autorizzata la cancellazione di vecchi checkpoint solo perché storici.
