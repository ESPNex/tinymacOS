# Esito finale — matrice VM residual

**ISO verificata:** `/var/tmp/tmc-build-fresh-rerun14/tinymacOS-10.2.6-x86_64.iso`  
**SHA-256:** `441eaafe80239692d92d5a8e56d3ebe5f59b6f532037f736572bd980f87937a1`

## Risultato

- Il runner sequenziale è terminato con exit code `0` e il messaggio `VM residual jobs ended`.
- Tutti i **113 job pianificati** hanno una ricevuta JSON con `passed: true`; nessun job pianificato è mancante o ha una ricevuta fallita.
- La matrice USB include i casi EHCI e xHCI su FAT32, NTFS, exFAT e TMCFS2, settori 512/4096 byte e le modalità installata/Recovery; tutti i casi schedulati sono PASS. Anche la sonda `USB-04-vm-simulation-only` è PASS.
- I risultati precedenti conservati e validati dallo stesso ISO includono Image4, Fusion APFS, real-Apple, container live e sonda nested installata mirata, MacBinary, AppleDouble e NTFS-stream nelle modalità documentate.
- Il job `volume-export` è PASS dopo aver ripristinato il bit eseguibile di `tools/run-qemu.sh` (errore iniziale del launcher/harness, non del test funzionale).
- Dopo il ripristino della fixture isolata, anche `catalogue` è PASS. La prima esecuzione si era fermata prima del boot per una fixture clone mancante; non era un esito del prodotto.

## Eccezione mantenuta esplicita

Il batch completo `containers-installed-full-original` resta **bloccato/non ripetuto** per il noto spostamento di path causato dall’adapter quando è collegato il disco aggiuntivo. L’evidenza del tentativo originale è conservata in `vm-residual/attempts/containers-installed-current-fail/containers-installed.json`; la sonda mirata `container-nested-installed-targeted` ha invece passato. Non va interpretato come un PASS del batch completo.

La matrice di job è conclusa, ma `all_61_closed` resta intenzionalmente `false`: la chiusura di tutti i 61 criteri richiede revisione per criterio e non si deduce dal solo conteggio dei job.

## Evidenze

- Stato e ricevute persistenti: `vm-evidence/status.json` e gli altri file in `vm-evidence/`.
- Log/ricevute di esecuzione correnti: `/var/tmp/tmc-matrix-441eaafe8023/vm-residual/`.
- ISO immutata: SHA-256 riportato sopra.
