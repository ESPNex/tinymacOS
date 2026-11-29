> **Aggiornamento successivo:** [M8-FUSION-SIGILLO-CORPUS.md](M8-FUSION-SIGILLO-CORPUS.md). Implementazione Fusion RO e audit con ancora esterna, corpus macOS sealed autentico, nuova build e regressione corrente. Le indicazioni sotto sul rinvio della matrice al prossimo turno sono storiche e superate dalla successiva richiesta di eseguire nello stesso turno. Nessuna accettazione finale M8 viene dedotta.

# M8 — APFS avanzato: checkpoint implementato, non accettazione finale

## Stato corrente

Implementazione nativa originale read-only, test mirati PASS e nuova build riuscita. **Non sono chiusi tutti i residui richiesti.** Fusion, verifica completa e fidata del sigillo, corpus autentico avanzato e gli altri residui del piano restano aperti. Il rifiuto sicuro non viene contato come supporto. Nessuna modifica a HID, input, font o asset protetti; versione pubblica invariata.

La precedente matrice host è stata fermata su richiesta dopo i primi **5 PASS**, senza fallimenti registrati ma senza completamento. Il prossimo giro parte da zero sul nuovo codice: **56 suite host** (aggiunta `apfs-advanced`), non 55 PASS ereditati. Il rapporto HFS e i suoi PASS guest descrivono la precedente ISO, non questa.

## Implementato

- **Snapshot espliciti:** percorso `/Test APFS/..snapshots/Nome snapshot/percorso` (o alias stabile `Volume N`). Catalogo paginabile e selezione nome→XID→metadati→**superblock fisico**, senza confonderlo con un OID virtuale. Verifica nome/UUID/gruppo e selezione OMAP alla transazione dello snapshot; oggetti OMAP successivi possono contenere mapping storici. Non seleziona automaticamente il blessed snapshot di boot.
- **Sealed/noheader:** parsing dell'integrity metadata, rifiuto sigillo dichiarato rotto/algoritmo sconosciuto, gestione dei 32 byte di header azzerati senza alterare il layout TOC; hash SHA-256, SHA-512/256, SHA-384 e SHA-512 di radice e figli FS. Supporto child OID+hash da 72 byte e mapping OMAP NOHEADER, utilizzabili dal decoder FS sealed con hash verificato.
- **Fext:** lettura degli extent separati per private ID/indirizzo logico, anche con albero multilivello; controlli lunghezze, allineamento, sovrapposizione, limiti e cicli. Restano disponibili clone stream, letture parziali, Unicode, symlink e decmpfs nel perimetro testato.
- **Firmlink System→Data:** flag BSD e xattr `com.apple.fs.firmlink` inline o streamed; risoluzione del percorso con suffisso sulla sola coppia System/Data con stesso gruppo UUID non nullo, feature di volume-group e partner univoco. Rifiuta partner assente/ambiguo, errori e firmlink durante una vista snapshot. Non simula il volume unificato bidirezionale completo di macOS.

File principali: `storage/apfs.c`, `storage/apfs_advanced.h`, `storage/apfs_hash.h`. SHA-256 usa il core esistente; famiglia SHA-512 originale secondo FIPS180-4. Layout secondo [Apple File System Reference](https://developer.apple.com/support/downloads/Apple-File-System-Reference.pdf), edizione 2020-06-22; nessun codice FUSE/Apple copiato in produzione.

**Confine crittografico:** verificare gli hash dell’albero FS non autentica l’origine dell’integrity metadata. Non vengono verificati tutti i record file-data hash né una catena di fiducia Apple del sigillo. L’albero fext conserva i controlli strutturali/Fletcher, non una nuova garanzia crittografica end-to-end. Non presentare questa lettura RO come verifica completa SSV, secure boot o certificazione di integrità dei dati.

## Test eseguiti sul codice corrente

Ricevute in `evidence-m8-apfs-advanced/`.

| Gate mirato | Esito |
|---|---|
| APFS avanzato | PASS, 30 layout authored × O1/O2 = **60 CASE**, ASan+UBSan |
| Regressione completa ordinaria su sealed | PASS, **26** esecuzioni aggiuntive del lettore reale |
| SHA-2 indipendente | PASS, **112 confronti** con Python hashlib, 4 algoritmi, confini padding fino a 64KiB |
| Apple volumes ordinari | PASS, **32 CASE** O1/O2, incluse decmpfs13/14 |
| Journal HFS regressione | PASS, suite corrente, incluse O1/O2 e invarianza sorgenti |
| M0 | PASS, 562 pin storici + 6 estensioni storage-only revisionate, inventario UI aggiornato |
| Build pulita | PASS, exit0; 118 warning, nessuna nuova diagnostica APFS |
| Fingerprint durante i test mirati | PASS, `source-changes.json = []` |
| Hash delle immagini fixture prima/dopo | PASS, nessuna write callback consentita |
| Runner guest APFS e orchestratore prossimo turno | Solo `py_compile`/help; **non eseguiti in VM** |

I test APFS coprono radici fisiche e virtuali/noheader, rami hashed, fext multilivello/ciclo, snapshot con contenuto storico distinto, firmlink streamed e partner ambiguo; letture complete/parziali/EOF, OOM di stat e fault sorgente con cleanup. I 30 layout avanzati sono **generati appositamente**, non volumi prodotti da macOS. I codec upstream restano nel loro perimetro freestanding non strumentato; non viene inventata una prova di interoperabilità autentica.

### Artefatto nuovo

- ISO esterna: `/var/tmp/tmc-m8-apfs-next/build/tinymacOS-10.2.6-x86_64.iso`
- SHA-256 ISO: `07ed34b235b5c5380836afee828618f21866fdd0b171653c8ec269fa7cdf7984`
- SHA-256 KernelCache: `acf99434e7eed66595f82c675fa7bfc18850b836d05dd878042e3f5a07a937f9`
- **Nessun PASS guest o hardware ancora attribuito a questa ISO.** La ISO HFS `b9eeea68…` è storica.

## Prossimo turno: avvio immediato della matrice fresca

Comando preparato: `bash workspace/local-10.3/macroblocco-8/START-MATRICE-POST-APFS.sh` dalla radice workspace. Non è stato eseguito in questo turno, come richiesto. Usa output nuovo, controlla SHA ISO e fingerprint sorgenti, avvia prima le 56 suite host e poi, sequenzialmente, APFS live/Recovery ottica e HFS live/Recovery ottica. Le VM non vengono sovrapposte al carico host.

L’orchestratore è `tinymacOS/tests/run-m8-post-apfs-matrix.py`; il runner nuovo APFS è `tinymacOS/tests/apfs_advanced_guest.py`. I runner nuovi sono predisposti ma non ancora validati con una VM. Timeout/errori fermano la sequenza; output vecchio non viene mescolato.

Questo è lo **stadio automatizzato iniziale**, NON tutta l’accettazione del piano completo: vanno ancora eseguiti sullo stesso artefatto corpus Apple autentico, percorsi installato/Recovery interna/trasporti, UI/trasferimenti/cataloghi/collisioni/lock, fault/IRQ-off/timeout e gli altri gate tracciati. L’accettazione fisica resta separata. Riferimento completo: `PIANO-TEST-COMPLETO-10.3.md`.

## Residui non cancellati dal piano

1. **Fusion**: coppia di device, marker tier2, middle-tree e cache write-back coerente. Attualmente rifiutato, non supportato.
2. **SSV completo**: fiducia del sigillo, file-data hash, varianti non coperte e corpus macOS autentico; gruppi System/Data bidirezionali/snapshot non simulati.
3. HFS journal/alias autentici avanzati; alias v3/rete/bookmark fuori dal supporto v2 già implementato.
4. Varianti residue container/segmenti/NDIF/fork e liste NTFS previste dal piano, non risolte con questo checkpoint APFS.
5. Matrice software completa e distinta accettazione fisica. Nessuna dichiarazione finale M8/10.3, video, upload Drive o Vercel.

Il checkpoint risponde alla richiesta di implementare e committare subito il lavoro verificato, ma **non equivale alla chiusura di tutti i residui**. Commit/push e verifica remota sono registrati separatamente in `private-backup/git-history/` per evitare un hash autoreferenziale nel commit.
