# M8 — alleggerimento checkpoint e integrazione NTFS nella namespace

> **Aggiornamento: push riuscito dopo autorizzazione GitHub CLI.** `main` remoto = `503ce8e3a7e5d5147119b20ea759803ff66016fd`, verificato via Git e API autenticata; clone remoto nuovo, albero identico e fsck PASS. Bundle incrementale locale eliminato solo dopo queste verifiche. Le sezioni sul precedente blocco di autenticazione restano storiche. Le successive modifiche avanzate NTFS restano non committate e non sono incluse in questo push. Ricevuta: `evidence-m8-ntfs-namespace/push-verified.json`.

**Stato: avanzamento parziale, non release 10.3.** Questo aggiornamento supera il limite “solo reader privato RO” del pacchetto precedente per i percorsi qui effettivamente verificati. Non chiude gli altri requisiti M8.

## Push richiesto: tentato, non riuscito

Richiesto il push fast-forward del checkpoint locale `503ce8e3a7e5d5147119b20ea759803ff66016fd` su `ESPNex/tinymacOS`, senza force o riscrittura. Letto prima il remoto: `main` è ancora il parent atteso `558d813d4481449344a5d5c84b71212b35605f8a`.

Git HTTPS ha risposto: **`could not read Username for 'https://github.com': No such device or address`**. Nessuna credenziale GitHub disponibile nelle variabili d'ambiente pertinenti, nessuna configurazione gh/SSH nell'utente di workspace; il connettore GitHub ha restituito `unsupported`. Non è stato aggirato il controllo, nessuna credenziale pubblicata e nessun push dichiarato come riuscito. Serve predisporre un accesso Git autenticato nell'ambiente; non incollare token in chat o nei sorgenti.

### Peso locale ridotto senza perdere il checkpoint

Per non lasciare il costo di circa 35 MB durante il blocco di autenticazione:

- Creato bundle **incrementale da 763.124 byte**, contenente il checkpoint e dipendente dal parent pubblico esatto `558d813…`.
- Fatto **un nuovo clone pubblico indipendente**, verificati i prerequisiti del bundle, importato il delta e ricostruito `503ce8e3…`.
- Verificati **SHA del commit e dell'albero identici**, `git fsck --full` exit 0.
- Solo dopo sostituito il bundle completo persistente da 34.899.286 byte con `private-backup/git-history/m8-checkpoint-incremental.bundle`.
- Liberati **34.136.162 byte**. Originale completo conservato in `/var/tmp/tmc-m8-next/full-checkpoint-before-compaction.bundle` per questa sessione, non nel backup persistente.
- Istruzioni di ripristino, SHA256 e dipendenza esplicita aggiornati in `private-backup/git-history/m8-checkpoint.json` e nella ricevuta corrente.

**Non è un push riuscito, né un backup autonomo dell'intera storia.** Per ripristinare il delta serve il parent pubblico, come provato dal clone nuovo. I vecchi riferimenti al bundle completo nei rapporti precedenti sono storici e superati da questa ricevuta. Il commit non è stato cancellato o modificato.

## Implementazione produzione

### Namespace NTFS effettiva

Modificati `storage/ntfs_resize.c` e il bridge `compat/ntfs/volume.c`:

- I percorsi pubblici accettano ora i selettori **RO** di leaf `file:stream`, `file:stream:$DATA` e `file::$DATA`.
- `stat` individua dimensione e flag RO dell'attributo selezionato; `read` apre quel preciso attributo nel motore NTFS nativo, invece di usare sempre `AT_UNNAMED`.
- Il percorso base viene separato dal selettore senza mutare la richiesta originale, con conversione UTF-16 e limite di 255 unità per il nome dell'attributo.
- Tipi diversi da `$DATA`, nomi assenti/vuoti non validi, selettori non terminali o su directory e UTF-8 non valido non sono trasformati in letture del dato senza nome.
- Scrittura, creazione, rimozione e rename da/verso qualsiasi selettore ADS sono **rifiutati prima di mount RW, scritture o flush**. `::$DATA` è anch'esso un alias esplicito RO, non una scorciatoia per aggirare protezioni.
- L'enumerazione resta quella dei file, senza stream sintetici. Il dato senza nome non viene modificato dalla selezione.

Questa estensione non modifica il formato persistente, `Dirent` o i driver input/HID e non dichiara una namespace ADS RW completa o tutte le regole Windows.

### Probe immagini NTFS avanzato

In `fs/images.c`, il probe filesystem usa ora `fv_mount_alloc` con allocator del manager e **`fv_release` anche sui fallimenti**. Risolve il limite del vecchio probe senza allocator su record MFT grandi e bootstrap ATTRIBUTE_LIST del `$MFT` frammentato.

I nuovi casi manager attraversano il vero preflight di pubblicazione, navigano il volume e leggono integralmente lo stream residente da 6.000 byte, con normale rilascio e sweep OOM del manager.

## Test eseguiti

### Host indipendente e regressioni

- Corpus creato da **mkntfs/ntfscp**, riferimenti byte per byte da **ntfscat**, non dal parser in prova.
- Reader privato: test O1/O2 ASan+UBSan PASS già conservati e ripetuti.
- **Bridge namespace nativo normale e ASan+UBSan: PASS** per stream residente e non residente Unicode da 131.101 byte, `::$DATA`, letture complete/offset/tail/EOF, assenza di entry ADS in directory, rifiuti di tipi e percorsi malformati, errore I/O e lettura successiva riuscita.
- Tutte le mutazioni tramite selettori rifiutate, contatori scritture/flush zero, canary esterni invariati, SHA del volume indipendente invariato.
- Manager completo ampliato: **100 casi PASS** (prima 96), nei due modi UBSan con stack reale e ASan su stack host. Include NTFS a record grandi e `$MFT` frammentato.
- Regressione NTFS RW originale con `ntfscat` e `ntfsresize` indipendenti: **PASS normale + sanitizer**; read/write/truncate/append/rename/delete originali conservati.
- NTFS avanzato, lifetime FS2/snapshot/manager e namespace estesa: **PASS**.
- **M0 PASS**: 562 input byte-locked + 6 estensioni storage già revisionate, 185 file / 2.693 letterali. Inventario UI cambiato soltanto per lo spostamento di riga del letterale `/`; nessun nuovo testo UI.

Le 53/53 suite del precedente pacchetto restano una ricevuta sul codice precedente, non un nuovo verde automaticamente attribuito a questo intervento. La regressione mirata corrente è distinta dalla futura matrice finale completa.

### Build e guest reale

Build completa: **exit 0**, 118 warning, non warning-free. ISO sperimentale ancora 10.2.6:

`3447ee53f8b5f80938bf579d792b7dd3f2ee029af36663ee1c0d88c60b01e32e`

**Live e Recovery ottica PASS, 15 comandi ciascuna**, con input USB virtuale e verifica pixel/framebuffer. Disco NTFS prodotto indipendentemente da mkntfs/ntfscp, con MacBinary I NDIF/ISO nell'attributo nominato `image`; ntfscat ha verificato prima tutti i byte del backing.

Provati nel Terminale reale:

1. Lettura isolata del dato senza nome.
2. Lettura dello stream residente `:note` e `:note:$DATA`.
3. Attach dello stream `:image`, lettura reale di `/proof.txt` dal volume montato, rifiuto di unmount della sorgente, verify onesto senza checksum e detach.
4. Stesso ciclo con `:image:$DATA`.
5. Rilettura del dato senza nome invariato e unmount della sorgente dopo il rilascio.
6. Spegnimento pulito; SHA dell'intero backing NTFS identico prima/dopo in entrambe le modalità.

Questo prova il percorso **Terminale → stat/open namespace → ImageSource privato/pin → manager → filesystem interno**, non soltanto il reader host. Non è ancora accettazione Finder grafica, installato/Recovery interna, performance ADS o hardware fisico.

## Residui e consegna

Restano aperti almeno: AppleDouble/resource fork esterno con lifetime di entrambi i file, metadati distribuiti nei segmenti e corpus NDIF storico aggiuntivo; journal HFS/alias; APFS sealed/Fusion/snapshot/firmlink; integrazione ottimizzazione paginazione e misure guest; gate chooser completo e matrice finale sullo stesso artefatto, inclusi installato/Recovery interna e test fisici separati.

**Nessun video finale, bump a 10.3, release o push riuscito in questo aggiornamento.** Video italiano M8 su Drive e pubblicazione 10.3 restano successivi all'accettazione completa. Le modifiche nuove sono non committate, con patch, copie sorgenti e hash conservati nelle evidenze correnti.

Evidenze non-image: `evidence-m8-ntfs-namespace/manifest.json`. Niente fixture/dischi/font Apple, screenshot, credenziali o ISO nel pacchetto persistente.
