# Fase 1 — Contratto neutro e inventario delle API

Stato: **eseguita**. Il contratto è in `include/fs_contract.h`, il dispatcher in
`fs/fs_contract.c`, l'adattatore TMCBFS2 in `fs/fs_tmcbfs2_backend.c`, i test in
`tests/fs_contract_host.c`. Nessun call site del kernel è stato cambiato e
nessuna scrittura APFS è abilitata: questa fase aggiunge una superficie, non la
usa ancora.

## Perché un contratto

Oggi `fs/namespace.c` chiama `fs2_*` direttamente, con stato globale implicito
(`static Tmc2 fs;` in `fs/tmcbfs2_runtime.c`). Finché è così, "sostituire il
backend" significa riscrivere il namespace, e non esiste modo di far convivere
due filesystem per una migrazione verificata. Le due regole che rendono sicuro
il passaggio:

1. **`FS_CTL_NOENT` (-2) significa "non è mio", non "non esiste".** Solo quel
   valore autorizza il dispatcher a provare il backend successivo. Qualsiasi
   altro valore — errori compresi — è una risposta definitiva. Il namespace già
   usa `-2`/`-3` in questo modo (`if(r==-2)r=fs2_stat(...)`), quindi i valori
   sono fissati da `_Static_assert` e non possono derivare.
2. **Un backend che dichiara `FS_CAP_WRITE` e riceve un'operazione mutante che
   non implementa risponde `FS_CTL_UNSUPPORTED`, mai `FS_CTL_OK`.** Un successo
   silenzioso è indistinguibile da una scrittura riuscita.

Il commento in `APFS-NATIVE-REPLACEMENT.md` lo diceva già: *"Non usare fallback
su TMCBFS2 per errori APFS: ciò potrebbe scrivere nel filesystem sbagliato."*
Qui è il dispatcher a impedirlo, non la disciplina di ogni call site.

## Inventario: le 34 API, con la semantica APFS decisa

"APFS" qui significa *cosa il backend APFS deve fare*, non cosa fa oggi.
`storage/apfs.c` implementa solo la colonna "Oggi".

### Namespace e file

| API | Oggi (TMCBFS2) | Semantica APFS richiesta | Capability |
|---|---|---|---|
| `fs2_mount` | `tmc2_mount` su volume globale | Risolvere container + volume per ruolo; decifrare se cifrato; rifiutare più volumi dello stesso ruolo | `READ` |
| `fs2_home_bind` | nome utente in `home_name[48]` | Nessun equivalente: la home è un percorso APFS. Diventa una preferenza in `/Library/…`, non stato del backend | — |
| `fs2_stat` | `tmc2_stat` | Lookup dentry → inode, `nchildren`/`nlink` dalla union a 0x38 | `READ` |
| `fs2_list` | `tmc2_dir_visit`, restituisce un **conteggio** | Stesso contratto: conteggio ≥ 0, altrimenti errore. Paging con cookie, mai un array dimensionato sul numero di file | `READ` |
| `fs2_create` | `tmc2_create` | Nuovo inode + DSTREAM + dentry + OMAP, un solo XID | `WRITE`, `DIRS` |
| `fs2_remove` | `tmc2_remove` | Riferimenti: hardlink → contatore; directory vuota; extent liberati solo a contatore zero | `WRITE` |
| `fs2_move` | `tmc2_move` | Rinomina atomica = cancellazione dentry + inserimento, stesso XID | `WRITE` |
| `fs2_open`/`close`/`read`/`seek` | per-handle in `FD` | Invariati: l'APFS non cambia la semantica dei descrittori. `seek` oltre EOF è legale in lettura | `READ` |
| `fs2_write`/`write_at` | `tmc2_write` | File data → CHECKPOINT_DATA dell'XID corrente; extent + inode + dentry in METADATA. `write_at` non applica la policy di troncamento dell'editor | `WRITE` |
| `fs2_touch` | crea se manca | Aggiorna `mod_time`; se manca, crea come `fs2_create` | `WRITE` |

### Stato del volume e utente

| API | Oggi | Semantica APFS richiesta | Capability |
|---|---|---|---|
| `fs2_account` | slot privati in `Tmc2` | Nessun posto in APFS: gli account stanno in un file protetto del volume dati, non in slot del filesystem | `ACCOUNTS` |
| `fs2_prefs` | scrive un plist in `/Library/Preferences` | Identico: è già un file, quindi è già APFS-compatibile | `WRITE` |
| `fs2_info` | blocchi usati, snapshot, generazione | Da Spaceman (`sm_free_count`) e dal catalogo snapshot, non da un contatore del backend | `READ` |
| `fs2_enc` | interroga il volume | Da `apfs_fs_flags` + keybag: stato 0/1 e `locked` | `ENCRYPTION` |

### Snapshot

| API | Oggi | Semantica APFS richiesta | Capability |
|---|---|---|---|
| `fs2_snap_create` | `tmc2_snapshot` | `apfs_snap_metadata` nel `snap_meta_tree` di root, + snapshot del container OMAP: un albero congelato, non una copia | `SNAPSHOT` |
| `fs2_snap_list`/`page` | catalogo `Tmc2` | Enumerazione del `snap_meta_tree`, stessa forma (`SnapInfo`: nome, data, id) | `SNAPSHOT` |
| `fs2_snap_restore` | ripristino in place | Richiede il volume di lavoro sostituito dal volume snapshot: rifiuto esplicito finché non è implementato | `SNAPSHOT` |
| `fs2_snap_delete` | + `tmc2_collect` | Rimuove il record e libera i blocchi che solo quello teneva | `SNAPSHOT` |
| `fs2_snap_verify` | verifica struttura | Verifica checksum dell'albero + riferimenti extent | `SNAPSHOT` |

### Disco e installazione (fuori dal namespace)

Queste non passano dal contratto: operano su un disco grezzo, non su un mount.
Restano dove sono.

| API | Nota |
|---|---|
| `fs2_install_data`, `fs2_install_encrypted` | Scrivono un albero di sistema: richiedono CRUD + cifratura |
| `fs2_disk_verify`, `fs2_disk_reset`, `fs2_disk_backup`, `fs2_disk_present` | I/O su partizione, non su mount |
| `fs2_disk_rekey_reset`, `fs2_external_import`, `fs2_snapshot` | idem |

## Cosa il contratto NON copre, e perché

- **Hardlink e cloni.** TMCBFS2 non li ha; APFS sì. Finché il contratto non ha
  un'operazione, un APFS che li incontra in lettura deve preservarli e rifiutare
  di crearli. Non vanno inventati in fase 1.
- **xattr e resource fork.** Nessun call site li usa oggi. Aggiungerli al
  contratto senza un chiamante sarebbe una superficie non testata.
- **Permessi e timestamp.** `Dirent` porta solo `id/parent/dir/ro/size/name`.
  APFS ha modo/uid/gid/orari completi; il contratto li espone quando esiste una
  UI che li mostra. Per ora il backend deve conservarli fedelmente, non inventarli.
- **Fusion, volumi sigillati, crittografia per-file.** Rifiuto esplicito, come
  già fa il preflight.

## Verifica

`tests/fs_contract_host.c` (17 controlli, tutti verdi) prova le regole del
dispatcher con backend finti, senza disco:

- una chiamata implementata è servita dal primo backend che risponde;
- un backend senza l'operazione viene saltato;
- **un errore è definitivo**: il test conta le chiamate al backend successivo e
  verifica che sia zero, cioè che non ci sia stato fallback;
- i conteggi (`fs2_list`, `read`, `write`) non vengono interpretati come stati;
- una chiamata che nessuno implementa è `NOENT`, non un errore;
- le capability sono l'unione dei backend registrati;
- un registro vuoto risponde `NOENT` invece di dereferenziare.

I due file compilano con i flag del kernel (`-ffreestanding
-mgeneral-regs-only -Wall -Wextra`), e `fs/namespace.c` continua a compilare
invariato: la fase 1 aggiunge codice senza cambiarne il comportamento.

L'adattatore TMCBFS2 dichiara `FS_CAP_CRASH_SAFE` **non** impostato di
proposito: la proprietà non è mai stata verificata con immagini di crash, e
dichiararla sarebbe la stessa affermazione non provata che questa serie di
lavori ha passato il tempo a rimuovere.

## Cambio di comportamento: nomi APFS (fatto prima della fase 2)

Il comportamento più visibile all'utente che TMCBFS2 aveva e APFS non ha è il
confronto dei nomi. TMCBFS2 usava `eq()`, cioè uguaglianza di byte: `Readme.txt`
e `README.TXT` erano due file diversi, `café` in NFC e in NFD pure, e un nome
era limitato a **47 byte**. APFS non è così, e nessuna applicazione scritta per
macOS se lo aspetta.

`storage/fs_names.c` implementa le regole APFS documentate:

| Regola APFS | Prima (TMCBFS2) | Ora |
|---|---|---|
| UTF-8 valido obbligatorio, rifiutato non riparato | controlli solo su byte < 32 e `/` | `fs_name_check` valida le sequenze UTF-8, rifiuta overlong e surrogati |
| comparison normalization-insensitive in tutte le varianti | no | sì (Unicode 9.0 pinnato) |
| variante macOS di default case-insensitive | no | sì, con folding completo (`Straße` = `STRASSE`) |
| massimo 255 UTF-16 code unit | 47 **byte** | 255 code unit; un emoji conta 2 |
| code point non assegnati rifiutati | non controllato | rifiutati |
| nome conservato come scritto (case e normalizzazione) | conservato | conservato, non normalizzato su disco |

Il lavoro Unicode non è stato riscritto: `apple_unicode.c` aveva già la
normalizzazione Unicode 9.0 pinnata e l'hash22 APFS (CRC-32C dello UTF-32LE
normalizzato, 22 bit bassi), verificati dai test APFS esistenti. `fs_names.c` è
il livello di policy che decide *cosa* chiedere e rifiuta ciò che APFS rifiuta.

TMCBFS2 ora usa queste regole: `tmc2_lookup` confronta come APFS, e
`tmc2_create` non permette più un gemello che differisce solo per maiuscole o
normalizzazione. `tests/tmcbfs2_names_host.c` lo prova su RAM, 20 controlli,
sotto ASan+UBSan; il test completo del core resta bloccato da un `ftruncate` da
16 TiB che il sandbox non consente (era già così prima di questo lavoro).

**Limite dichiarato:** il campo nome su disco di TMCBFS2 è di 48 byte, quindi un
nome APFS valido più lungo viene **rifiutato**, non troncato. Troncare
aliaserebbe due nomi distinti su una sola voce. La capacità completa arriva con
un formato che ha campi a lunghezza variabile — cioè APFS.

## Lo shift: il namespace non conosce più il backend

Prima di questa modifica `fs/namespace.c` chiamava `fs2_*` in 26 punti. TMCBFS2
non era *un* filesystem: era **il** filesystem, e ogni operazione del kernel
nominava il suo formato.

Ora `fs/namespace.c` non contiene **nessuna** chiamata a un backend. Tutto passa
da `fsctl_*`, che interroga i backend registrati in ordine di priorità:

| Prima | Ora |
|---|---|
| `fs_init`: `if(!fs2_mount())panic("TMCFS2 ...")` | registra i backend; il primo che monta è la radice |
| `fs_stat`: `vol_stat(...)`, poi `fs2_stat(...)` | `vol_stat(...)`, poi `fsctl_stat(...)` |
| `fs_read/write/seek/close`: `fs2_*` diretto | `fsctl_*` |
| `fs_snap_*`, `fs_info`, `fs_enc`: `fs2_*` diretto | `fsctl_*` |
| `fs_touch`, `account_sector`, `fs_saveprefs`: `fs2_*` | `fsctl_*` |

TMCBFS2 è ora **un backend registrato** (`fs/fs_tmcbfs2_backend.c`), non il
filesystem. Quando APFS saprà montare e servire una radice, si registra per
primo e TMCBFS2 diventa il fallback — senza toccare un solo call site.

Due cose restano esplicitamente fuori dal contratto, e sono documentate nel
codice invece che nascoste:

- **`fs2_snapshot`** è l'export dello stato del kernel per l'installer, non
  un'operazione di mount: serializza stato vivo, non contenuto del volume.
- **`fs2_install_data`, `fs2_disk_*`, `fs2_external_import`** operano su una
  partizione grezza, non su un mount.

**Bug trovato durante lo shift:** avevo riscritto `fs_move` in modo che il
fallback copia-e-cancella scattasse su `FS_CTL_UNSUPPORTED` del backend nativo.
Ma `fs2_move` restituisce 0 o -1, mai -3: nel codice originale il `-3` poteva
venire solo dal livello volumi (percorsi su filesystem diversi). La mia
condizione avrebbe reso `cross_move` irraggiungibile — `vol_move==0` è sempre
falso, e il compilatore lo segnalava. Ripristinata la semantica originale.

### Verifica dello shift

`tests/namespace_dispatch_host.c` (7 controlli) riproduce le due decisioni che
il namespace prende e le prova contro il dispatcher vero:

- un'operazione che declina (`FS_CTL_NOENT`) passa al backend nativo, come prima;
- un backend registrato per primo risponde prima di ogni fallback;
- **un errore vero non viene ritentato** su un altro backend: il test conta le
  chiamate e verifica che siano zero;
- senza backend la risposta è `NOENT`, non un crash e non un successo;
- tutte e 21 le entry point del contratto linkano e rispondono.

`tests/test-fs-contract.sh` verifica anche, con `grep`, che `fs/namespace.c` non
contenga più nemmeno una chiamata diretta a un backend: se qualcuno ne
reintroduce una, il test fallisce.

Il kernel compila per intero (`arch/ kernel/ drivers/ fs/ storage/ crypto/`,
zero errori) con i flag di `build.sh`.

## Cosa resta a TMCBFS2, e perché non è ancora il momento

| Elemento | Stato | Perché resta |
|---|---|---|
| Magic `TMCBFS2`, formato su disco, `tmcbfs2.h` | resta | è il formato dell'unico backend che sa montare e scrivere; senza, il sistema non si avvia |
| Snapshot CoW, doppio superblocco | resta | APFS ha la stessa proprietà ma il suo codice non la implementa: toglierla lascerebbe zero snapshot |
| Cifratura per volume, backup, import | resta | nessun equivalente APFS verificato |
| 16 stringhe utente "TMCBFS2" | resta | vedi sotto |

Sulle stringhe: la richiesta era di non tenerle. Il motivo per cui non le ho
ancora cambiate è che oggi direbbero il falso — l'installer scriverebbe
"Creazione APFS non riuscita" mentre crea un TMCBFS2. **Ma lo shift appena
fatto è esattamente il prerequisito per cambiarle senza mentire:** ora
l'interfaccia può leggere il nome del backend dal contratto
(`fsctl_backend_name()`) invece di avere "TMCBFS2" scritto nel testo. Quando
APFS sarà registrato come primario, le stringhe cambieranno da sole.

## Prossimo passo