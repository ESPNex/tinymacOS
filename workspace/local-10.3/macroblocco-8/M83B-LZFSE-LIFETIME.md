# M8.3b — LZFSE incrementale e lifetime delle sorgenti

> **Rapporto del checkpoint precedente.** Lo stato corrente di gate/scheduler e la nuova ISO sono in `M83B2-GATE-PREEMPTION.md`. Le prove e i limiti sotto rimangono associati alla build precedente.

**Checkpoint corrente.** Supera il limite «LZFSE ancora stateless nel manager» del precedente `M83B-DECODIFICHE.md`. M8.3b e M8 restano incompleti: nessuna release o pubblicazione anticipata.

## Codice aggiunto

`storage/image_stream.c` conserva ora anche lo stato LZFSE tra letture del medesimo run UDIF. Gestisce i percorsi FSE, LZVN e raw attraverso il decoder upstream, con history scorrevole da 256 KiB, output da 32 KiB e buffer dell’input codificato inizialmente da 64 KiB, espandibile se serve un blocco FSE completo. Non alloca l’intero output decompresso.

Restano la validazione completa prima della prima finestra, controlli di fine stream/lunghezza/bounds, source-error poisoning, cleanup e rewind. LZFSE riusa le allocazioni al rewind; non richiede una nuova validazione finché sorgente e metadati trattenuti restano immutabili. I chiamanti generici di `image8_codec_read` restano volutamente stateless: l’ottimizzazione non presume immutabili tutte le sorgenti né modifica automaticamente i reader dei carrier Apple.

Nessuna modifica a decoder upstream, handler input/HID, lock, scheduler, ABI o versione pubblica.

## Gate correnti

| Gate | Esito |
|---|---|
| Cursore | **18 casi PASS**, O1/O2 ASan+UBSan. ADC/zlib/bzip2/XZ e LZFSE FSE/LZVN/raw da 4 MiB; zlib e LZFSE da **129 MiB**. Confronto completo dei byte, validation-before-output, EOF/bounds, rewind, errori I/O/OOM e cleanup. |
| Manager/ImageSource/reader | **46 casi PASS**, 23 fixture in due modalità. Include i cinque codec con file da 4 MiB, ciascuno letto in 1.024 richieste posizionali con confronto del contenuto, rewind e coda. |
| Lifetime TMCFS2 | **2 modalità PASS** collegando backend FS2, manager, sorgente, snapshot e collector reali; confini host di piattaforma/lock dichiarati. |
| Build | **PASS** completa di app/kernel/Recovery/EFI/ISO; warning presenti. Nuovo sorgente anche compilato separatamente freestanding con warning trattati come errori. |
| Live retail | **45 comandi PASS**, inclusi cinque DMG compressi e immagini annidate. Tastiera virtuale reale e risultato riconosciuto sul framebuffer, nessun servizio di test iniettato. |
| M0 | **PASS**: 563 file protetti + 5 integrazioni esplicite; hash storici e pin input invariati. Testo/ordine dei 2.671 letterali UI invariati; aggiornato soltanto l’inventario generato. |

Sanitizer applicati al nostro codice e agli adapter, non agli oggetti codec upstream. La modalità UBSan usa il vero trampoline dello stack sorgente e ne verifica l’indirizzo; la modalità ASan usa lo stack host. Non dichiarano il cambio stack compatibile con ASan.

### LZFSE: conteggi e campioni CPU host

| Output verificato | Input letto dalla validazione | Input letto da tutto il decode incrementale | Input per 8 finestre stateless | Picco allocazioni immagini tracciate |
|---|---:|---:|---:|---:|
| 4 MiB FSE | 68.859 B | 68.859 B | 550.872 B | 889.632 B |
| 129 MiB FSE | 143.323 B | 143.323 B | 1.146.584 B | 889.632 B |

Il picco include le allocazioni del cursore e della validazione, **non** tutto il manager/kernel né i buffer host della fixture. Dipende dallo stato/blocchi del formato, non da un limite universale di memoria per qualsiasi immagine.

Campione O2 sanitizzato da 129 MiB: validazione **1.610,1 ms CPU**, decode incrementale completo **1.272,8 ms CPU**, prime 8 finestre incrementali **5,2 ms CPU**, stesse 8 finestre stateless **10.154,4 ms CPU**. Per un confronto del costo iniziale sommare validazione + prime 8 finestre. Sono singoli campioni host, non tempi guest o IRQ-off; escluso il confronto dei byte e inclusi callback/allocatore.

Nel gate manager LZFSE, la lettura del file dopo attach/stat genera zero nuove callback verso il backing: input già trattenuto nei buffer/cache. **Non significa zero decode o zero CPU**, e non include il costo dell’attach.

## Lifetime verificato con backend TMCFS2 reale

Nuovi `tests/image_source_lifetime_host.c` e `test-image-source-lifetime.sh`:

- Writer preesistente impedisce l’attach; dopo l’attach il pin dell’inode impedisce scrittura, cancellazione e rimozione ricorsiva del contenitore.
- Il rename può legittimamente conservare l’inode: il test verifica che il contenuto resti leggibile e che il nuovo percorso non aggiri il pin. Nessun blocco artificiale del rename aggiunto.
- Il restore del filesystem live è bloccato mentre dipende da esso un’immagine nativa collegata.
- Un’immagine tratta da snapshot resta byte-identica dopo overwrite e cancellazione del file live, eliminazione di uno snapshot estraneo con collector reale e restore del live.
- Snapshot sorgente e checkpoint «Copia locale» non possono essere eliminati/sostituiti mentre usati da un’immagine. Dopo detach, sostituzione e rilascio del vecchio root riescono.
- Fallimenti delle allocazioni fino al primo attach riuscito, sia su sorgente nativa sia su snapshot: nessun pin, device o allocazione del manager residuo.

Questi test verificano le protezioni esistenti insieme al nuovo decoder; **non sono l’implementazione di un nuovo lock preemptible né prova di concorrenza**.

## Prova live sulla nuova ISO

Sorgente disposable FAT32/NVMe, QEMU TCG 2 vCPU / 768 MiB. Ripetuti anche ISO/zlib, HFS+/APFS strutturali e i quattro codec del checkpoint precedente. Aggiunti:

1. Attach DMG LZFSE, SHA-256 corretto del file da 4 MiB e detach.
2. Attach DMG zlib contenente un secondo DMG LZFSE.
3. Figlio corrotto rifiutato, senza impedire il successivo attach del figlio valido.
4. Detach e umount del padre bloccati mentre il figlio è collegato.
5. SHA-256 corretto del file nel figlio `disk2`, verify, detach figlio, detach padre e inventario finale vuoto.
6. SHA-256 completo del disco sorgente invariato prima/dopo: `cebd5b3ff143c6bdc283481abc0a183bf922cdd802831064c53a1c39d6432dec`.

Campioni da Invio al risultato atteso riconosciuto nei pixel: attach LZFSE **0,957 s**, hash file **0,426 s**; attach padre zlib **0,917 s**, attach figlio LZFSE **0,921 s**, hash annidato **0,422 s**. Esclusa la digitazione, inclusi QMP/cattura/ricerca pixel. Una sola esecuzione: non misure di latenza input, IRQ-off o benchmark prima/dopo.

Le fixture contenitore sono assemblate separatamente; l’encoder LZFSE è il pacchetto esterno `lzfse==0.4.2`, non il decoder di prodotto. Non sono immagini macOS certificate. I 129 MiB sono verificati nel gate host, non dimostrati da questa prova live da 4 MiB.

## Provenienza e riproduzione

ISO provata: **`040a34f4027099896270609fb89cc937357cb1a659fc8ffd1e72568c881e645a`**.

Artefatto esterno: `/var/tmp/tmc-m83b-next/build/tinymacOS-10.2.6-x86_64.iso`. Non è persistito nel workspace; il fingerprint non costituisce backup dell’ISO.

**Prove persistenti:** `evidence-m83b-lzfse-lifetime/manifest.json`, con fingerprint sorgenti/test/ISO e 19 file adiacenti: log, ricevuta live, screenshot e provenienza encoder. Le prove precedenti non sono state sovrascritte.

```sh
# Dipendenza esclusivamente dei generatori di fixture; installare fuori workspace.
python3 -m pip install --target /var/tmp/tmc-test-python -r tests/requirements-image-stream.txt
export PYTHONPATH=/var/tmp/tmc-test-python
bash tests/test-image-stream.sh
TMC_M81_WORK=/var/tmp/tmc-m83b-next/manager bash tests/test-image8-manager.sh
bash tests/test-image-source-lifetime.sh /var/tmp/tmc-m83b-next/manager
TOOLROOT=/var/tmp/tmc-m8-current/toolroot TMC_BUILD=/var/tmp/tmc-m83b-next/build bash build.sh
python3 tests/image8_manager_guest.py /var/tmp/tmc-m83b-next/build/tinymacOS-10.2.6-x86_64.iso /var/tmp/tmc-m83b-next/manager --bulk --nested
python3 tests/test-m0.py
```

Per build/guest servono toolchain e utility configurate con `tools/env.sh` come nel checkpoint. Il file requirements fissa versione e hash del sorgente dell’encoder; modulo e fixture non vengono inclusi nel prodotto.

## Residui vincolanti

- **M8.3b.1:** costo iniziale sincrono della validazione, revalidazione al cambio run, replay dei prefissi per seek indietro/miss del working set, corpus e misure più ampi. Il cursore copre ora tutti e cinque i codec UDIF già supportati, non soltanto quattro.
- **M8.3b.2:** fs_gate/IRQ-off e ownership/preemption sicura ancora da risolvere; concorrenza, stress e matrice più ampia di sorgenti/stack. LAPIC/PIT possono schedulare anche contesti kernel: non abilitare ingenuamente gli IRQ sotto il lock ricorsivo posseduto dalla CPU. Nessun handler input/HID modificato.
- **M8.3b.3–5:** restano funzioni Apple avanzate, segmenti/NDIF e namespace/NTFS esattamente come in checklist. Nessuna voce viene rimossa o chiusa dalle nuove prove di decodifica/lifetime.
- **M8.4:** matrice finale live/Recovery/installato, USB/filesystem/4Kn/fault/input/prestazioni/grafica.

Nessun nuovo commit/push, bump versione, release, upload o video finale. Workspace corrente inferiore a 128 MB.
