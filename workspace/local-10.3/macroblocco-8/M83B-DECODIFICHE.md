# M8.3b — checkpoint decodifiche comuni

> **Rapporto storico del checkpoint precedente.** Per LZFSE incrementale, lifetime e nuova ISO vedere `M83B-LZFSE-LIFETIME.md`. I numeri e le prove sotto restano associati alla build precedente.

**Esito:** ottimizzazione implementata e verificata per ADC, zlib, bzip2 e XZ. Il sotto-perimetro M8.3b.1 resta **parziale**; M8.3b e M8 non sono conclusi.

## Implementazione

- Nuovo cursore incrementale utilizzabile soltanto su sorgenti trattenute, immutabili/pinnate. `open` decodifica e valida l’intero run prima di poter restituire la prima finestra, anche senza CRC dichiarato.
- Letture successive in avanti conservano lo stato del decoder. I seek indietro fuori dalla finestra interna ripartono dal prefisso; non rimuovono la validazione iniziale.
- Manager integrato con **tre finestre decodificate LRU da 64 KiB** (192 KiB totali), oltre alla cache sorgente e allo stato del codec. Memoria non proporzionale alla dimensione decompressa; il dizionario richiesto dal formato può comunque essere grande.
- La prima soluzione a due finestre falliva il gate integrato: rilettura metadati + lettura dati a cavallo del confine provocavano espulsioni ripetute. Diagnostica fallita conservata separatamente; tre finestre superano il caso. Non è una soluzione universale a ogni working set casuale.
- Cambio run, errore e detach rilasciano il cursore prima del parser e della sorgente. Il decoder stateless rigoroso resta disponibile per i chiamanti generici.

## Gate eseguiti

| Gate | Risultato e limiti |
|---|---|
| Cursore | **10 casi PASS**, O1/O2 ASan+UBSan: quattro codec da 4 MiB e zlib da 129 MiB. Contenuto completo, tail-validation prima della prima finestra, EOF/bounds, rewind, I/O, OOM e cleanup. Oggetti upstream non sanitizzati. |
| Manager + sorgente + filesystem | **44 casi PASS**: 22 fixture in due modalità. UBSan con il vero stack dedicato; ASan con stack host. Inclusi quattro file da 4 MiB, ciascuno letto in 1.024 richieste posizionali da 4 KiB, con confronto byte per byte, rewind e coda. |
| Build | **PASS**, app/kernel/Recovery/EFI/ISO; restano warning. |
| Live retail | **32 comandi PASS** con tastiera reale virtualizzata e riconoscimento del risultato sul framebuffer, senza servizi di test nel guest. Percorso comune ISO/zlib, HFS+/APFS strutturali, quattro DMG con file da 4 MiB e SHA-256 verificato. Inventario finale vuoto. |
| M0 | **PASS**, 563 file protetti + 5 integrazioni esplicite; hash storici e pin input invariati. Inventario UI riallineato dopo verifica che testo e ordine dei 2.671 letterali non cambiano: ora include 179 file. |

### I/O attraverso il filesystem reale, su host

Conteggi del backing **dopo attach e stat** durante la lettura sequenziale dei 4 MiB; non includono i costi iniziali di verify/validazione.

| Codec | Byte letti dal backing | Callback |
|---|---:|---:|
| ADC | 4.194.304 | 64 |
| zlib | 4.132.980 | 64 |
| bzip2 | 447.025 | 7 |
| XZ | 3.463 | 1 |

I conteggi dipendono anche dalla cache sorgente calda da 64 KiB. Non equivalgono al volume totale di lavoro del decoder né a una misura di latenza.

### Campione CPU host del solo decoder

O2 con sanitizer; nanosecondi di CPU del processo, convertiti in millisecondi. Escluso il confronto del contenuto; inclusi callback e allocatore. Un singolo campione per fixture: **non benchmark guest o hardware**.

| Codec | Validazione intera iniziale | Decode incrementale prime 8 finestre | Decode stateless delle stesse 8 finestre |
|---|---:|---:|---:|
| ADC, 4 MiB | 53,7 ms | 6,4 ms | 244,9 ms |
| zlib, 4 MiB | 15,3 ms | 0,8 ms | 39,4 ms |
| bzip2, 4 MiB | 417,5 ms | 63,6 ms | 3.399,2 ms |
| XZ, 4 MiB | 31,5 ms | 3,9 ms | 182,2 ms |
| zlib, 129 MiB | 465,4 ms | 0,6 ms | 1.041,6 ms |

Per confrontare il costo iniziale, **sommare validazione + prime 8 finestre** del cursore. L’attach può inoltre eseguire una verifica checksum separata. La memoria massima tracciata dal test zlib 129 MiB è 113.904 byte; non include il resto del manager. I conteggi e i tempi completi sono nel log.

### Campione live sulla nuova ISO

QEMU TCG, 2 vCPU, 768 MiB, backing FAT32 su NVMe virtuale. Tempo monotono host da Invio al risultato atteso riconosciuto nei pixel; esclusa la digitazione, **inclusi QMP, cattura schermo e ricerca pixel**. Una sola esecuzione per codec; non misura IRQ-off, fluidità grafica o latenza input. Non esiste qui un confronto guest prima/dopo.

| DMG | Attach | SHA-256 del file da 4 MiB |
|---|---:|---:|
| ADC | 2,904 s | 1,992 s |
| zlib | 2,995 s | 1,484 s |
| bzip2 | 3,876 s | 1,827 s |
| XZ | 0,908 s | 0,894 s |

SHA-256 dell’intero disco sorgente, identico prima/dopo: `23b9202e16dee59478a1ce6954ee9860f30887dd337dc856eee1e527cc14cb5d`.

Le fixture Apple restano strutturali, non volumi macOS/fsck certificati. La prova hash da 4 MiB non costituisce una prova live di tutte le immagini oltre 128 MiB.

## Provenienza e riproduzione

ISO provata: `25877eded929d8b27cb940e51627f67e9f45e49ade8ebd010dabfc922e98f37c`, in scratch esterno `/var/tmp/tmc-m83b/build/tinymacOS-10.2.6-x86_64.iso`. Non è una release né un backup persistente dell’ISO.

Prove persistenti: **`evidence-m83b-1/manifest.json`**, con hash di sorgenti, test, ISO e dei 15 file di evidenza adiacenti. Include screenshot dei quattro hash, log della build e ricevuta live con i 32 comandi e i tempi. `diagnostic-two-window-failed.log` documenta il tentativo intermedio fallito, non un gate superato. Non sovrascrive le prove precedenti in `evidence-subblocks/`.

Comandi principali dalla radice sorgenti:

```sh
bash tests/test-image-stream.sh
TMC_M81_WORK=/var/tmp/tmc-m83b/manager bash tests/test-image8-manager.sh
TOOLROOT=/var/tmp/tmc-m8-current/toolroot TMC_BUILD=/var/tmp/tmc-m83b/build bash build.sh
python3 tests/image8_manager_guest.py /var/tmp/tmc-m83b/build/tinymacOS-10.2.6-x86_64.iso /var/tmp/tmc-m83b/manager --bulk
python3 tests/test-m0.py
```

Toolchain/utility devono essere disponibili come nell’ambiente di build (`tools/env.sh`). Fixture, dipendenze compilate e immagini grandi rimangono fuori dal workspace persistente.

## Requisiti che restano aperti

- **M8.3b.1:** LZFSE ancora stateless; costo della validazione iniziale, revalidazione quando si cambia run e ritorno, accessi casuali fuori working set, corpus e misure guest più ampie.
- **M8.3b.2:** fs_gate/IRQ-off, preemption sicura e ownership, lifetime/concorrenza, stress di sorgenti annidate/snapshot. Nessun cambiamento input/HID; nessuna abilitazione ingenua degli interrupt sotto lock CPU-owned.
- **M8.3b.3:** APFS sealed/Fusion/checkpoint tree/snapshot/firmlink; HFS journal dirty/hardlink directory/alias/FastUnicodeCompare completo; LZBITMAP e corpus indipendente. Cifratura/password resta esclusa.
- **M8.3b.4:** segmenti e NDIF, identità/ordine/risoluzione/pin dell’insieme e decodifica reale.
- **M8.3b.5:** migrazione namespace PATHLEN/Dirent/ABI, attribute list/compressione/record NTFS oltre 4 KiB.
- **M8.4:** matrice integrata live/Recovery/installato, USB/filesystem/4Kn/fault/input/prestazioni/grafica.

**Nessun commit/push nuovo, bump versione, release, upload o video finale.** La richiesta estesa dell’utente è interamente mantenuta nella checklist; il successo di questo checkpoint non ne chiude le voci residue.
