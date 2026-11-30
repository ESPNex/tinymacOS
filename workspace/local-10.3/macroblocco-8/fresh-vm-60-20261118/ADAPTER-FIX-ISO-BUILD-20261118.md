# Fix adapter container installato e rebuild ISO

## Adapter

Aggiornato `m8-vm-residual-adapter-external.py`: in modalità installed-adapted l’aggiunta del disco OS sposta ora gli identificativi letterali `disk0 → disk1`, `disk1 → disk2` **e `disk2 → disk3`**. Il terzo mapping mancava; il test container installed leggeva `/Volumes/disk2s1/bulk.bin` quando il child nested è su `/Volumes/disk3s1/bulk.bin`.

Verifica eseguita: parsing Python/AST e mapping statici PASS; il mapping trasforma il path fallito in `disk3s1` e lascia invariato `disk3s1`. **La matrice completa non è stata ripetuta**, come richiesto. La verifica statica non sostituisce il nuovo guest PASS del batch CONTAINER-12.

## Rebuild

Build completata con exit code 0 da `/home/user/tinymacOS/build.sh`.

ISO: `/var/tmp/tmc-build-adapter-pathfix/tinymacOS-10.2.6-x86_64.iso`  
Dimensione: 228.575.232 byte  
SHA-256: `441eaafe80239692d92d5a8e56d3ebe5f59b6f532037f736572bd980f87937a1`

Hash identico alla ISO precedente, atteso: la modifica riguarda il test adapter esterno, non il prodotto incluso nell’ISO.

## Commit/push

Non eseguiti: né `/home/user/tinymacOS` né `/home/user/workspace/local-10.3/macroblocco-8` sono checkout Git (`.git` assente sotto `/home/user`), quindi non sono disponibili branch, commit base o remote. Per committare e pushare serve il checkout Git canonico o un remote/branch fornito dall’utente.
