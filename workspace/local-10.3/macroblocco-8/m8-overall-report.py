"""Render the completed overall-gate report from preserved external receipts."""
from pathlib import Path
import json
P=Path('/var/tmp/tmc-overall');D=Path('/home/user/workspace/local-10.3/macroblocco-8')
def load(n):return json.loads((P/n).read_text())
v=load('final-verification.json');assert v['finalchecks_exit']==0
h=load('codec-performance/result.json');g=load('guest-codec-performance.json');assert h['passed'] and g['passed']
codecs={'adc':0x80000004,'zlib':0x80000005,'bzip':0x80000006,'xz':0x80000008,'lzfse':0x80000007}
ct=[];gt=[]
for name,c in codecs.items():
 s=h['summary'][str(c)];ct.append(f"| {name} | {s['validation_cpu_ns']['median']/1e6:.3f} | {s['forward_cpu_ns']['median']/1e6:.3f} | {s['random32_cpu_ns']['median']/1e6:.3f} | {s['peak_codec_bytes']['maximum']/1024:.1f} | {s['allocation_calls']['median']:g} |")
 s=g['summary'][name];fmt=lambda k:f"{s[k]['median']:.3f} / {s[k]['p95_nearest_rank']:.3f}";gt.append(f"| {name} | {fmt('attach_seconds')} | {fmt('first_full_read_seconds')} | {fmt('warm_full_read_seconds')} |")
real={r['test']:r for r in load('finalchecks-current.json')['rows']};rt=[]
for mode,label in [('live','Live'),('installed','Installato senza ISO'),('recovery','Recovery interna senza ISO')]:rt.append(f"| {label} | PASS, 17 comandi, {real['real-fonts-'+mode]['seconds']:.3f} s | PASS, 5 comandi, {real['real-sealed-'+mode]['seconds']:.3f} s |")
text='''# M8 — Gate complessivi e prestazionali: esiti e fix

**Esito: prove software sotto elencate PASS dopo i fix al banco prova; accettazione complessiva dei 61 gate ancora APERTA.** Tutti i processi di questa campagna sono terminati; non ci sono test lasciati RUNNING. Non è una release 10.3 né una certificazione fisica.

## Artefatto e sicurezza

- Base Git: `271fd2717db40d74e128e6afe444812a58a872cd`. Le nuove modifiche sono **solo test/harness**, non ancora un nuovo commit di release.
- ISO sperimentale **10.2.6**, stessa identità binaria per tutta la campagna, ricontrollata al termine:

```text
ISO       66d2ecb42a3396c236c49f0cafb9e8a83d358b2223af8becf06bc40802334d5d
Kernel    57a32cf89bc91aefdfddb8f0005c0f436827c49cb7a5791ac134b021e0b96cfc
Recovery  457154040b1cf1dbb87069e7b61b44c793ee98a541656b0c488cea6bac9ff85f
EFI       b7b35118939b3c5996fe00d9e6df081a65f146fbbc234349bc9bd90571b45b49
```

- **Nessuna modifica al runtime, agli handler HID/input, ai font, agli asset o agli upstream.** M0 finale PASS: 562 input byte-locked, mutation test e sei sole estensioni storage storiche già revisionate; pin input invariati.
- QEMU **10.0.13**, TCG, OVMF; RAM e CPU dichiarati nei singoli harness. Un guest alla volta; benchmark serializzati, senza altri test concorrenti. Media, toolchain e build in `/var/tmp`, nessun disco utente.
- Workspace finale circa **75,5 MB**, sotto entrambi i limiti 128.000.000 B e 128 MiB; ricevute compatte circa 1,76 MB, nessun media o corpus Apple persistito.
- Build riuscita con **118 warning registrati**, non una build “zero warning”. Inclusi warning upstream Linux/NTFS: non sono stati nascosti o risolti alterando i pin.
- Hash sorgenti prima/dopo della regressione host: `[]` modifiche. Ultimo runner: **18/18 invocazioni PASS**, exit 0, hash sorgenti prima/dopo `[]`. Le due fasi precedenti conservano gli exit nonzero e le modifiche test-only avvenute durante la loro esecuzione; nessun reset delle ricevute.

## 1. Gate funzionali completati

| Prova | Esito corrente | Durata del run valido |
|---|---|---:|
| Installazione GUI 512 B, OpenCore/NVRAM, boot senza ISO, Recovery interna e reinstallazione conservativa | PASS | 194.757 s |
| Installazione GUI NVMe 4Kn, boot senza ISO, Recovery interna, dati/snapshot conservati | PASS dopo correzione harness | 187.465 s |
| Backup locale tramite UI, modifica/ripristino e controlli persistenti | PASS, 6 verifiche | 234.902 s |
| Finder: menu, taglia/incolla, drag, Option-copy, collisioni, clipboard, lock e coldboot | PASS, 11 verifiche | 347.431 s |
| Utility Disco: 43 snapshot, pagine reali, verifica e apertura Finder, sidebar Snapshot | PASS, 4 verifiche | 95.087 s |
| Chooser: salvataggio reale del documento 128 KiB, nome esatto, hash fresco e coldboot | PASS, 8 verifiche; fixture stress dichiarata | 97.400 s |
| FAT32/NTFS/exFAT RW, trasferimenti Finder e CLI, export volume/snapshot in due vere nuove partizioni | PASS, 6 verifiche; sorgente nativa e partizione preesistente invariate | 466.230 s |
| Recovery ottica su GPT Windows senza tinymacOS: cursore nativo e guida corretta, nessuna scrittura | PASS; due posizioni cursore, accordo pixel 100% | 18.170 s |
| Aspetto, priorità, Mission Control/ottica e mount | PASS, quattro harness distinti | ricevute individuali |
| Animazioni e drag reversibile, endpoint geometrici esatti | PASS, 5 cicli per overlay nel rerun finale | 133.304 s |

Il documento stress del chooser proviene dalla fixture di backup dichiarata: il test **non** spaccia dati preparati host per testo digitato nel guest. Il successivo salvataggio, hash e coldboot sono reali. Per NTFS i controlli host (`ntfsresize`, `ntfsfix -n`, `ntfscat`) non sono Windows `chkdsk` né una certificazione completa del filesystem.

### USB, contesa e fault

- **16/16 casi USB PASS**: xHCI/EHCI × FAT32/NTFS/exFAT/TMCFS2 × LBA dispositivo 512/4096. **32 avvii, 208 comandi registrati**, 2132.921 s.
- Ogni caso: GPT primario/backup con CRC, proprietà LBA QEMU verificata, lettura/hash, copia, smontaggio/rimontaggio, hash dopo secondo avvio a freddo, controlli host e hash invariato fuori dalla partizione.
- È una matrice **live + secondo cold live**, non anche la stessa matrice completa installato/Recovery. exFAT usa settori filesystem **512 B anche sul dispositivo 4Kn**. Il valore `filesystem_sector_bytes=16384` nelle ricevute TMCFS2 indica il **blocco nativo di 16 KiB**, non il settore del dispositivo, dichiarato separatamente.
- FAT: estrazione mtools + fsck.fat; NTFS: estrazione ntfscat + ntfsfix non distruttivo; exFAT: lettore progetto + fsck.exfat indipendente; TMCFS2: lettore/verificatore progetto. Gli ultimi due oracoli contenuto non sono spacciati per implementazioni indipendenti.
- **USB hotplug/mount/eject: 2/2 PASS**, xHCI ed EHCI.
- **Contesa/preemption/kill: 6/6 PASS**, NVMe/xHCI/EHCI × UP1/SMP2; altri quattro run NVMe-UP portano a cinque ripetizioni della medesima configurazione per il gate temporale.
- **Timeout nativi: 2/2 PASS**, NVMe/AHCI, input osservato durante DMA in attesa, errore prima dell’unthrottle, terminale utilizzabile e backing invariato.
- **USB fault: 4/4 PASS**, timeout e Ctrl-C + `device_del` reale su entrambi i controller, drenaggio mailbox/contatori, avanzamento generazione e nessuna immagine pubblicata su errore. Nessuna latenza USB fisica dedotta da questi test QEMU.

## 2. Regressione host e fix del banco

La regressione unica ha eseguito **59 suite in 2604.099 s: 58 PASS e una FAIL** (`image-source-lifetime`, exit 134). Mancavano nella preparazione globale `._double-raw-v2.img` e `double-raw-v2.img`; l’assert di apertura della fixture falliva prima del relativo sottocaso AppleDouble.

Generato il corpus container omesso, **l’intera suite lifetime è stata ripetuta ed è PASS** in 25.500 s, sia con UBSan sul trampoline reale sia con ASan sullo stack host. Nessuna modifica produttiva, nessun assert indebolito. Il runner salvato genera ora anche le fixture container.

**Copertura finale: tutte le 59 componenti hanno un’esecuzione valida PASS, ma non è un nuovo singolo run pulito 59/59.** L’originale exit 1 e il retry rimangono distinti in `host-coverage-after-fix.json`; FINAL-01 non viene chiuso per ricomposizione silenziosa.

Altri fix, tutti test-only, seguiti da rerun completi pertinenti:

1. F2/F11 obsoleti sostituiti con Spotlight/Terminale e apertura Installer via comando nativo; account corretto `Fs2Install`.
2. Command per scorciatoie finestra/clipboard, Option per copy-drag, Command-Control-Q per lock; nessuna modifica al gestore input.
3. Chooser avviato con argomento fixture corretto e clone del backup UI seminato, non della sola installazione vuota.
4. Catalogo: individuazione e scroll della vera voce **Snapshot**, non coordinata fissa ormai corrispondente a Libreria.
5. Recovery: riferimento al cursore `.cur` corrente e relativo hotspot, non vecchio sprite; aspettativa testuale aggiornata alla stringa effettiva del supporto di installazione.
6. Finalizzatore animazioni: l’assenza di un output opzionale non maschera più l’assert guest.

## 3. Prestazioni misurate

**Per ogni distribuzione n=5, il p95 empirico nearest-rank coincide con il massimo: non è una stima robusta della coda.** Tempi guest host-monotonic fino ai pixel attesi, comprensivi di QMP, cattura, ricerca e gap tastiera; esclusa la digitazione dove indicato. Nessuna sottrazione arbitraria dell’overhead, nessuna misura FPS/GPU/IRQ fisica.

| Gate, stessa configurazione per le cinque ripetizioni | Mediana | p95 = max | Target locale |
|---|---:|---:|---|
| Spotlight mentre verify FS lungo detiene l’owner, NVMe-UP/768 MiB | 0.309 s | 0.339 s | ≤1 s: soddisfatto |
| Spotlight mentre attach FS lungo detiene l’owner, stessa VM | 0.304 s | 0.328 s | ≤1 s: soddisfatto |
| Finder pagina 18, dataset 1100 file e 20 snapshot | 0.6354 s | 0.6380 s | ≤2 s: soddisfatto |
| Chooser pagina 18, stesso dataset | 0.6218 s | 0.6251 s | ≤2 s: soddisfatto |
| Aspetto: ultima variazione osservata nel ROI, sei transizioni, cinque boot separati | distribuzioni separate | peggiore 0.6754 s | osservazione grafica, non FPS |

### Codec: host O2, cinque campioni per codec

4 MiB, fixture di encoder separato e pattern deterministico. Dati restituiti confrontati esattamente; validazione completa prima dell’output, input forward limitato, tail caldo senza nuove letture, random/rewind, assenza leak. Conteggi heap del decoder, **non RSS dell’intero processo**. Sanitizer separati dalle distribuzioni; gli oggetti codec freestanding non sono strumentati in questo benchmark.

| Codec | Validazione CPU mediana ms | Forward CPU mediana ms | Random32 CPU mediana ms | Picco heap max KiB | Allocazioni mediane, workload completo |
|---|---:|---:|---:|---:|---:|
'''+ '\n'.join(ct)+'''

### Codec: integrazione guest reale, 25 campioni

TCG, 2 CPU/768 MiB, backing FAT32/NVMe, una VM; ogni campione esegue attach, hash completo iniziale, nuovo hash completo e detach. **25/25 PASS contenuto**, backing SHA invariato. “Freddo” indica una nuova attachment, non un drop della page cache host; il secondo hash completo non equivale al piccolo tail cache-hit del benchmark host.

Valori **mediana / p95**, secondi, Enter→pixel; non includono la digitazione:

| Codec | Attach | Primo hash 4 MiB | Secondo hash completo |
|---|---:|---:|---:|
'''+ '\n'.join(gt)+'''

**Criticità prestazionale osservata — attach ADC/zlib:** sono dell’ordine di 30–41 s in questa prova TCG. Il benchmark non impone una soglia CPU inventata e non dimostra che questi percorsi siano ottimali. Non è stato rivendicato alcuno speedup senza baseline omogenea. Il close/open-switch host è esplicitamente un **modello**, non un benchmark dell’effettivo cambio run interno al manager: PERF-01 integrale rimane aperto per quella parte.

## 4. Corpus Apple autentico, tre ambienti

Originali riscaricati e ricontrollati per SHA, esterni al workspace; pacchetti font soltanto letti/hashati, mai installati o redistribuiti.

| Ambiente | SF-Mono + NY autentici | AppCryptex macOS 13.5 autentico |
|---|---|---|
'''+ '\n'.join(rt)+'''

Font: verify/attach/list/hash completo pkg/pin sorgente/detach, più rifiuto immagine corrotta senza pubblicazione; confronto host dei package con 7-Zip. AppCryptex: attach/list/hash del file compresso reale/pin/detach. Backing SHA prima/dopo identici in tutti i sei guest.

In aggiunta, **audit host O1/O2 ASan/UBSan PASS** del sigillo con ancora esterna pinned: **2001 segmenti, 21.069.824 byte logici padded**, negativi pin/UUID/snapshot/I/O/OOM/tamper e leak. Il file compresso di riferimento (1118 B, SHA `ec44095a…ce6ac2`) è riconfermato tramite parser APFS 7-Zip per il resource fork e API upstream libzbitmap separata dall’adapter del progetto. L’estrazione logica diretta 7-Zip rifiuta quel codec ed è stata registrata come fallita, non trasformata in successo.

**Audit rispetto a un root hash esterno ≠ autenticazione della firma/policy Apple.** Non sono certificati signer Image4, trust anchor Apple, corpus Fusion autentico o guest full-seal audit. Il corpus AppCryptex non è rinominato corpus Fusion/snapshot/firmlink.

## 5. Limiti di accettazione, senza PASS automatici

Restano distinti dal risultato dei test qui eseguiti:

- singolo run unico host 59/59 pulito e tracciabilità completa di tutte le 61 righe del piano;
- stessa intera matrice USB filesystem/settori anche installato/Recovery e ulteriori combinazioni previste; exFAT native-sector 4Kn non provato da un filesystem 512-on-4Kn;
- benchmark manager run-switch reale e confronto before/after omogeneo; nessuna ottimalità dichiarata per attach ADC/zlib;
- chiusura delle varianti residue del piano e corpus avanzati autentici HFS/Fusion/snapshot/firmlink; autenticazione/policy Apple completa, non sostituibile con il solo root hash pinned;
- **hardware fisico BLOCKED**, non disponibile in questo banco QEMU.

Non sono quindi stati fatti bump 10.3, commit/push finale di release, video conclusivo o upload Drive; nessun deploy Vercel. I test falliti precedenti, i limiti e gli exit reali restano nelle ricevute.

## Ricevute e riproduzione

- [Verifica finale](evidence-m8-overall/final-verification.json), [manifest SHA](evidence-m8-overall/manifest.json).
- [Run iniziale](evidence-m8-overall/current.json), [follow-up](evidence-m8-overall/followup-current.json), [ultima fase](evidence-m8-overall/finalchecks-current.json).
- [Host originale e retry](evidence-m8-overall/host-coverage-after-fix.json).
- [Matrice USB](evidence-m8-overall/usb-filesystems/result.json), [UI sotto contesa](evidence-m8-overall/filesystem-ui-performance-summary.json), [grafica](evidence-m8-overall/appearance-performance-summary.json).
- [Codec host](evidence-m8-overall/codec-performance/result.json), [codec guest](evidence-m8-overall/guest-codec-performance.json), [toolchain, warning e sicurezza](evidence-m8-overall/toolchain-and-safety.json).

Comandi completi, durate, exit, hash log, provenance e risultati guest sono preservati senza media Apple o screenshot. Runner riproducibili: `m8-overall-gates.py`, `m8-overall-followup.py`, `m8-overall-finalchecks.py`; fetch/oracolo del corpus in `m8-fetch-sealed-corpus.py` e `m8-sealed-independent-reference.py`. Il follow-up salvato include la correzione della preparazione container; il run storico precedente conserva gli argomenti realmente eseguiti.
'''
(D/'M8-GATE-COMPLESSIVI-PRESTAZIONI.md').write_text(text)
print('WROTE',D/'M8-GATE-COMPLESSIVI-PRESTAZIONI.md',len(text.encode()),'bytes')
