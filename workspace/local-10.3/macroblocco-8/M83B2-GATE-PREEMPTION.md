# M8.3b.2 — pacchetto gate, preemption e lifetime

> Rapporto storico del checkpoint gate. Per l’avanzamento successivo su driver/fault, Unicode, contenitori e NTFS vedere `M83-INTEGRATO-DRIVER-APPLE-CONTENITORI-NTFS.md`; le ricevute di questo rapporto restano inalterate.

**Esito del checkpoint:** implementato e verificato un pacchetto di interventi collegati, non un singolo fix. Il percorso filesystem comune è ora schedulabile durante il lavoro lungo senza rendere ricorsivo per errore un lock posseduto da un altro task sulla stessa CPU. **M8.3b.2 resta parziale** per i residui fisici/fault e la matrice più ampia sotto indicati; M8 non è concluso.

## Interventi del sotto-macroblocco

| Intervento | Implementazione / verifica |
|---|---|
| Ownership del gate | `fs_gate` speciale, ricorsivo e posseduto dal **task**, non dalla CPU. Ticket FIFO; il token resta valido dopo preemption, migrazione e cambio stack sorgente. Gli altri `RecSpin` restano CPU-owned e IRQ-off. |
| Attesa | I chiamanti syscall in attesa cedono la CPU tramite il gate kernel di sleep, anziché impedire al proprietario preempted di riprendere. Conservati stato IRQ del chiamante e ricorsione. |
| Preemption protetta | Esecuzione filesystem IRQ-on autorizzata nel contesto syscall, con contatore per-CPU degli spinlock IRQ-off. Nessuna abilitazione ingenua degli interrupt sotto un altro lock CPU-owned. Boot/legacy mantengono il comportamento IRQ precedente. |
| Lifetime fino al confine syscall | Riferimenti per holder/waiter e pin della continuazione **anche dopo l’ultimo unlock**, fino al rilascio di uaccess. Scheduler/reaper non liberano prematuramente stack, task o VM. |
| Terminazione | Un task ucciso può completare soltanto la continuazione kernel protetta e rilasciare le risorse; il wrapper syscall impedisce poi il ritorno in user mode. Può avanzare anche se la sessione si blocca. Non è cancellazione istantanea del decoder. |
| Stack e lock ordering | Il kernel wait non azzera più il claim CPU prima di aver lasciato lo stack. Configurazione boot: ordine **FS → cfg → disco**, evitando l’inversione introdotta dal vecchio percorso di scrittura. |

File principali: `kernel/fs_gate.c`, `include/fs_unwind.h`, `include/spinlock.h`, `include/percpu.h`, `kernel/k.h`, `kernel/sched.c`, `kernel/syscall.c`, ramo kernel-wait di `arch/cpu.c` e `fs/install.c`.

Nessun handler HID/input modificato. Il blocco PIT/input di `dispatch` è verificato byte-identico al checkpoint precedente; M0 mantiene i propri hash/pin storici. Nessuna migrazione ABI utente o modifica di versione pubblica.

## Gate host e regressioni

- **Gate/ownership:** implementazione reale del gate, con IRQ/CPU/sleep simulati sul solo host. Otto thread, **24.000 grant e 48.000 acquisizioni comprendenti la ricorsione per modalità**, esclusione, token indipendente dalla CPU, IRQ restore, comportamento boot, wrap dei ticket e assenza di riferimenti residui. Normale e ASan/UBSan: PASS. La migrazione host è simulata cambiando lo slot CPU del chiamante, non è un timer guest.
- **Unwind:** percorsi reali `terminate`/`reap`, insieme alle decisioni runnable/session condivise con il kernel. Holder/waiter uccisi, pin della sola continuazione dopo unlock, claim CPU e task sibling trattenuti fino al rilascio; VM liberata una volta dopo il pin. Normale e ASan/UBSan: PASS.
- **Manager:** 46 casi PASS, inclusi cinque codec e file da 4 MiB. In questo harness i lock/piattaforma sono doppi host: non sostituisce la prova del nuovo gate.
- **Lifetime FS2:** due modalità PASS con backend TMCFS2, sorgenti, snapshot e collector reali; pin, modifiche live, restore/delete/checkpoint e OOM/cleanup.
- **Regressioni influenzate:** M3 contabilità/scheduler/VM/Monitor, runtime FS2, trasporto NVMe e UI streaming: PASS nelle modalità previste dai rispettivi script. Non equivalgono a collaudo hardware dei driver.
- **Contratti:** ordine dei lock, confine uaccess/pin, claim dello stack e blocco input originale: PASS. **M0 PASS**, 563 file protetti + 5 integrazioni esplicite, pin input invariati. Inventario UI: 180 file / 2.671 letterali, contenuto e ordine dei letterali invariati.
- **Build completa:** PASS, app/kernel/Recovery/EFI/ISO, con warning. `fs_gate.c` compilato anche separatamente freestanding con `-Wall -Wextra -Werror`: PASS.

## Prova live decisiva: una sola vCPU

Nuovo `tests/fs_gate_guest.py`: retail non strumentata con servizi di test, QEMU TCG **1 vCPU**, 768 MiB, sorgente FAT32/NVMe disposable. Il test usa tastiera virtuale e framebuffer. QMP legge soltanto contatori/ownership del kernel agli indirizzi ricavati da `kernel.debug`: nessuna scrittura di memoria/registri o iniezione di syscall.

Fixture: ISO da **135.641.088 byte** dentro UDIF LZFSE, file interno da **129 MiB**. L’encoder è soltanto una dipendenza esterna dei test, non codice di prodotto.

| Verifica | Risultato |
|---|---|
| Input durante verify lungo | Spotlight riconosciuto sul framebuffer mentre il gate era ancora posseduto: **0,307 s** dal relativo shortcut al risultato visibile. |
| Ctrl-C durante la continuazione | Input ricevuto; contatore di terminazioni differite **0 → 1**. Successivo `hdiutil info` completato con inventario vuoto, senza blocco del gate. |
| Contesa su UP | Secondo Terminale aperto mentre la verifica lavorava; richiesta `ls /Volumes` completata. Contatore attese **8 → 370** nella fase, non spin IRQ-off che impedisce al proprietario di riprendere. |
| Input durante attach lungo | Spotlight riconosciuto mentre il gate era ancora posseduto: **0,393 s**. |
| Contenuto oltre 128 MiB | Attach completato; SHA-256 dell’intero file da 129 MiB esatto: `1e45b72d6f011cf06fd17c7138ce857f6937f91dc4a27f6086ff74d657564f2a`. |
| Chiusura | Detach e inventario finale vuoto; hash dell’intero disco sorgente identico prima/dopo. |

Contatori complessivi finali della sessione: **2.466 switch con riferimento/continuazione filesystem**, 374 attese, 16.630 grant e una terminazione differita. Comprendono più operazioni e non rappresentano il numero di preemption del solo decoder.

Hash sorgente UP invariato: `c1226fce97d2e3b869adce8284366beb3b6d6d94d655f033df6068a4dcaf7287`.

I due tempi UI sono singoli campioni QEMU, includono QMP/cattura/ricerca pixel, non un massimo garantito o un confronto prima/dopo. La prova riguarda questi shortcut non dipendenti da una nuova richiesta filesystem. Una ricerca UI sincrona che richiede il filesystem può ancora attendere dietro il gate globale.

**Ctrl-C non promette aborto immediato o rollback di qualunque operazione:** la continuazione viene trattenuta per concludere e rilasciare le risorse in sicurezza. Il test di kill usa verify, non dimostra rollback automatico di un attach o di una scrittura arbitraria interrotti.

## Regressione live SMP sulla stessa build finale

**45 comandi PASS**, 2 vCPU: ISO/zlib, HFS+/APFS strutturali, cinque codec con hash dei file, DMG zlib → DMG LZFSE annidato, figlio corrotto rifiutato, pin del padre, verify/detach/inventario vuoto. Hash completo backing invariato. Non usate le vecchie ISO come prova per questo cambio di lock/scheduler.

Le fixture Apple restano strutturali, non corpus macOS/fsck certificato. Il gate UP prova davvero il payload da 129 MiB; il giro SMP mantiene i file da 4 MiB per la matrice dei codec.

## Provenienza e riproduzione

ISO finale provata in UP e SMP:

**`d1bb59278a3c216d598ffe9d90e8ef997f02d5b23e67138dce10aad976f43a2b`**

Artefatto esterno: `/var/tmp/tmc-m83b2/final-build/tinymacOS-10.2.6-x86_64.iso`. Non persistito nel workspace: l’hash non ne costituisce un backup.

Prove persistenti: **`evidence-m83b2-gate/manifest.json`**, con hash sorgenti/test/artefatti e **31 file** adiacenti: log host/build/live, ricevute UP/SMP, screenshot, metadati fixture e patch dell’implementazione. La patch non è un commit né sostituisce il backup finale indipendente richiesto. Prove precedenti conservate separatamente.

```sh
# Toolchain/utility come in tools/env.sh; encoder test fissato con versione/hash.
bash tests/test-fs-gate.sh
python3 tests/fs_gate_source_contract.py
TMC_M81_WORK=/var/tmp/tmc-m83b2/manager bash tests/test-image8-manager.sh
bash tests/test-image-source-lifetime.sh /var/tmp/tmc-m83b2/manager
bash tests/test-m3-acceptance.sh
bash tests/test-fs2-runtime.sh
bash tests/test-nvme.sh
bash tests/test-ui-stream.sh
python3 tests/test-m0.py
TOOLROOT=/var/tmp/tmc-m8-current/toolroot TMC_BUILD=/var/tmp/tmc-m83b2/final-build bash build.sh
python3 tests/make-fs-gate-fixture.py /var/tmp/tmc-m83b2/fixture
python3 tests/fs_gate_guest.py /var/tmp/tmc-m83b2/final-build/tinymacOS-10.2.6-x86_64.iso /var/tmp/tmc-m83b2/final-build/kernel.debug /var/tmp/tmc-m83b2/fixture
python3 tests/image8_manager_guest.py /var/tmp/tmc-m83b2/final-build/tinymacOS-10.2.6-x86_64.iso /var/tmp/tmc-m83b2/manager --bulk --nested
```

Per generare le fixture serve `lzfse==0.4.2` da `tests/requirements-image-stream.txt`, installato fuori workspace e raggiungibile tramite `PYTHONPATH`. Media, fixture grandi e oggetti restano esterni. Workspace corrente circa 99 MB, sotto 128 MB.

## Residui che impediscono la chiusura generale

1. **M8.3b.2:** Spin/polling fisici disco/controller/USB restano IRQ-off. Questa implementazione non ne certifica latenze sotto fault/timeout; resta lo stress più ampio di concorrenza, sorgenti, sessione e cancellazione. La prova di session lock/unwind è host, non un test live aggiuntivo della schermata di login.
2. **M8.3b.1:** costo della prima validazione, revalidazione al cambio run, seek/miss e corpus più ampio. Il nuovo gate rende schedulabile il decode comune, non elimina quei costi.
3. **M8.3b.3–5:** funzioni Apple avanzate, segmenti/NDIF e namespace/NTFS invariati nel perimetro e ancora aperti. Nessun requisito trasferito o cancellato per chiudere il blocco.
4. **M8.4:** Recovery/installato, USB/filesystem/4Kn/fault/input/prestazioni/grafica della matrice finale restano da completare.

Nessun nuovo commit/push, bump versione, release, upload o video finale. Git metadata storico ancora non ripristinato; non dichiarata una nuova pubblicazione.
