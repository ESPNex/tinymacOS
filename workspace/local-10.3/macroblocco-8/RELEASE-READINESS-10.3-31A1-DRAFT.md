# 10.3 / 31A1 — verifica di prontezza release (bozza, BLOCCATA)

**Decisione attuale: NO-GO per la pubblicazione.** Questa è una scheda di pre-release preparation, non una certificazione né un annuncio. Non sostituisce i gate di accettazione.

## Identità

| Elemento | Valore |
|---|---|
| Release candidata | tinymacOS 10.3 / 31A1 |
| Ramo locale | `tinymacos-10.3-31A1` |
| HEAD di partenza | `33fc1885ff81df9175351c667161892c594d6021` |
| ISO richiesta per distribuzione (BIOS+UEFI) | `/var/tmp/tmc-10.3-build-31A1-output/tinymacOS-10.3-x86_64-bios-uefi.iso` |
| SHA-256 BIOS+UEFI candidata | `d251d6c934677c0383e6e018d21a810661fe0592365b42103b9bec5bf434e45e` |
| ISO UEFI-only di sviluppo/test | `/var/tmp/tmc-10.3-build-31A1-output/tinymacOS-10.3-x86_64.iso` |
| SHA-256 UEFI-only | `cfa6bf46df88f9fb955868828b8e43d75a8d6ba428d11561f3edbf60ab940c3b` |
| Release/tag | non creati |
| `SHA256SUMS` della release | da generare solo per il pacchetto approvato |

## Verifiche e blocchi

| Gate | Esito | Evidenza / motivo |
|---|---|---|
| Versione/build candidate | PASS mirato | 10.3/31A1 riportati nell'audit e nei controlli della candidata; non equivale alla release accettata |
| Foundation host isolato | PASS | exit 0; log nella cartella acceptance. Il log mantiene ISO/guest/hardware pending |
| Matrix host fresca | **INCOMPLETA** | 58/62 PASS, 0 FAIL, 4 non avviate; stop esplicito su richiesta |
| Matrix guest fresca | **NON AVVIATA** | 0 guest nella campagna fresca |
| Test guest mirati sulla candidata | PASS circoscritti | M0 UI e un job installato/contenitori riportati come PASS; non chiudono tutti i gate e non sostituiscono la matrix |
| FINAL-02 storico | **INTERROTTO** | 62/62 host, 18 guest PASS, un job interrotto e 94 non avviati; non riprendere o rinominare come completo |
| ISO BIOS+UEFI candidata | **ISPEZIONATA, AVVIO NON TESTATO** | SHA-256 `d251d6c934677c0383e6e018d21a810661fe0592365b42103b9bec5bf434e45e`; catalogo presenta gli entry BIOS e UEFI. EFI.IMG 128 MiB; `Ldsiz 0` è il valore xorriso previsto quando supera il limite del campo legacy, non prova di errore. Ricevuta `boot_tested: false`, `matrix_tested: false` |
| ISO effettivamente pronta alla distribuzione | **NO-GO** | Accettazione completa non dimostrata; non è stato provato l'avvio BIOS+UEFI della stessa ISO |
| Accettazione hardware | **NON CERTIFICATA** | QEMU/software non sostituisce hardware fisico |

## Cosa manca per passare a GO

1. Decidere il perimetro finale dei 61 gate e concludere l'accettazione senza riusare esiti storici non compatibili con hash, script e adattatori correnti.
2. Non marcare come PASS i quattro host non eseguiti o i guest non avviati. Conservare le ricevute già registrate e aggiungere una nuova campagna solo con autorizzazione esplicita.
3. Eseguire un avvio BIOS e UEFI della stessa ISO dual-boot `d251d6c9…`; il warning `Ldsiz 0` è atteso per l'EFI.IMG da 128 MiB e non va trattato da solo come failure.
4. Rivedere l'intero diff locale di 19 file, verificare contratti/versioni e rieseguire i controlli pertinenti dopo ogni modifica.
5. Associare note, checksum, tag, commit finale e upload allo stesso SHA-256 dell'ISO accettata; verificare i metadati remoti dopo la pubblicazione.
6. Fare una prova di ripristino del backup indipendente prima di dichiarare concluso il commit finale.

## Sequenza di release già preparata, non eseguita

- Changelog/note: `docs/NOTE-10.3-31A1.md` (bozza esplicitamente non pubblicabile).
- Criteri di readiness: questo documento.
- Tag secondo convenzione storica: `v10.3-pre-release` solo se i gate software richiesti diventano accettati; altrimenti non creare tag di release.
- Commit finale: solo dopo l'accettazione, con diff esaminato e prove pertinenti completate. Non usare un messaggio che dichiari M8 o matrix completa nello stato corrente.
- Pubblicazione: ISO, `SHA256SUMS`, note e ricevuta di pubblicazione devono identificare esattamente l'artefatto accettato; read-back dei metadati/asset richiesto.

Il lavoro di preparazione non crea né sposta tag, non effettua push, non pubblica asset e non attribuisce esiti a test non eseguiti.
