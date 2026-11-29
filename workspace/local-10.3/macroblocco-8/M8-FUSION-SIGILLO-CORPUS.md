# M8 — Fusion RO, audit del sigillo e corpus macOS autentico

> **Riparazione successiva:** [M8-RIPARAZIONE-CACHE-MATRICE.md](M8-RIPARAZIONE-CACHE-MATRICE.md). Nuova ISO: HFS live/Recovery 30+30 PASS, Fusion completo 19+19 PASS e matrice host unica 58/58 PASS. I fallimenti descritti sotto restano ricevute storiche dell'artefatto precedente; non sono stati cancellati. Nessuna chiusura automatica dei 61 gate M8.

**Stato: avanzamento verificato, NON chiusura M8 né release 10.3.** La richiesta di completare tutti i residui in un unico turno non è stata soddisfatta integralmente. Questo rapporto non sostituisce i criteri del piano completo con il solo rifiuto sicuro, e non eredita PASS da ISO precedenti.

## Modifiche effettive

- Pairing APFS Fusion del backing selezionato con il compagno `.tier2`, con lifetime e pin di entrambi; controlli UUID, ruolo SSD/HDD e checkpoint. Indirizzamento tier2 con marker `0x4000000000000000` e risoluzione read-only del middle tree committed, comprese le mappature DIRTY autorevoli. Un errore della cache non ripiega sui dati HDD obsoleti. Non è replay universale della write-back cache e non è una prova su Fusion fisico o corpus Fusion prodotto da macOS.
- API nativa `apfs_volume_verify_seal`: confronto con un'ancora esterna contenente UUID, algoritmo, root hash e XID snapshot; visita dell'albero FS, copertura fext/file-info e verifica dei dati logici. SHA-256, SHA-512/256, SHA-384 e SHA-512. Report pubblicato soltanto dopo il successo completo; rollback in caso di errore.
- Interoperabilità corretta usando un vero AppCryptex sealed Apple: ruolo volume 0 valido; child value SHA256 compatto da 40 byte oltre al padded; child OID relativo all'OID della radice; indirizzo iniziale file-info espresso in byte e lunghezza espressa in blocchi; pagine compresse verificate dopo decompressione e zero-padding logico. Queste differenze non erano coperte dalle precedenti fixture.
- LZBITMAP: i resource slot decmpfs possono avere byte residui dopo il terminatore ZBM. Il nuovo percorso resource ammette tale layout, ma il decoder ZBM ordinario resta rigoroso sui trailing bytes. Nessuna modifica al decoder upstream pinned.
- UDIF standalone con segment number/count `0/0` accettato insieme a `1/1`; combinazioni miste rifiutate. Corretto il riferimento indipendente del corpus APFS storico per non includere ADS nell'estrazione dei dati ordinari.

## Corpus autentico e confine di fiducia

AppCryptex macOS **13.5 / 22G74**, membro `096-63034-082.dmg` estratto tramite HTTP Range dall'IPSW UniversalMac distribuito dal CDN Apple. Payload 18.874.368 byte; nessun download dell'intero IPSW da 12,9 GB. ZIP CRC controllato; SHA384 del payload uguale al digest Cryptex1,AppOS del BuildManifest; root hash estratto da un membro separato. Nessun font o payload Apple redistribuito nelle evidenze.

- SHA256 immagine: `d51423bf6b2614a21c99e6e4823d27487015eebf14c421362d96941801d1e6fe`.
- Audit O1 e O2, ASan+UBSan: **2.001 segmenti e 21.069.824 byte logici padded verificati**, zero leak. Ancora/UUID/snapshot errati, errore sorgente, primi otto boundary OOM e alterazione del dato compresso rifiutati.
- Due DMG APFS storici prodotti da macOS: **34 file/symlink per immagine × due modalità manager**, confronto integrale con 7-Zip, backing invariati.
- Corpus LZBITMAP upstream: **19 coppie**, O1/O2, letture posizionali/history, troncamenti/OOM e distinzione trailing ordinario/resource.

**Questo NON autentica una catena Apple Image4 o una boot policy.** L'ancora deve essere autenticata/provisionata dal chiamante. L'indagine separata sul ticket IM4M verifica matematicamente RSA-SHA384 con la chiave leaf incorporata, ma non verifica la catena fino alla root Apple né la policy: non viene presentata come autenticazione del firmatario. Il sigillo completo/fidato nel senso richiesto non è pertanto dichiarato concluso.

## Regressione corrente, senza occultare gli errori

- Suite Fusion/sigillo authored: **84 CASE PASS**, inclusi O1/O2, intervalli multipli con offset non nullo, alterazioni dati/fext/root/ancora, pairing e rollback.
- APFS avanzato e codec/corpus mirati: PASS; tutti i risultati e i log sono conservati.
- Prima esecuzione concorrente host+VM: due binari terminati con 137 e una VM interrotta; tentativo fermato e conservato separatamente. Nessun PASS completo dedotto da quel tentativo.
- Nuova sequenza host isolata: **57 suite eseguite, 56 PASS e una failure**, durata 2.613,175 s; fingerprint sorgenti invariato. Il gate lifetime riceveva una vecchia directory fixture senza la coppia AppleDouble e falliva all'apertura del file di input. Ripetuto con la directory completa: **PASS UBSan-stack e ASan-memory**, sorgenti invariati. Esistono quindi ricevute PASS correnti per tutte le suite implementate, ma **non è dichiarata una singola esecuzione pulita 57/57**.
- M0: PASS dopo aggiornamento e revisione dell'inventario statico. Conservato anche il precedente errore di inventario stale. **562 pin storici + 6 estensioni storage già revisionate**, nessun handler tastiera/mouse/HID o font/asset protetto modificato.

## Nuovo artefatto

Build completa kernel/app/Recovery/EFI: **exit 0, 118 warning**, sorgenti invariati durante la build. Dopo la build sono cambiati soltanto il JSON generato dell'inventario UI e un'aspettativa del runner guest Fusion (categoria di errore sorgente invece che filesystem). La produzione compilata è byte-identica al fingerprint della build.

- Versione pubblica: **10.2.6 sperimentale**, non 10.3.
- ISO SHA256: `3a738a5b6cf03d895de680ec6d496e5df18a7fc040b703424ddec9bd850a0b8a`.
- KernelCache SHA256: `4cf6e1e535300725d4bfd0cce73605ae55e90d10c0f56d6b78dddb24cd9c9f6a`.
- RecoveryKernel.elf SHA256: `58edd19674e42134340b19bfcc4e6e6c07ae8931c86dc5613816c482526692b7`.

Le prove VM completate sono registrate con la stessa SHA ISO, comandi reali da Terminale, input USB nativo e osservazione framebuffer. I risultati dettagliati sono in `evidence-m8-fusion-seal/`; nessun guest installato, Recovery interna o hardware viene automaticamente accettato.

L'AppCryptex autentico supera attach, navigazione, hash del file compresso rispetto alla decompressione upstream indipendente, rifiuto unmount del backing pinnato e detach sia live sia Recovery ottica, con backing invariati. Nel live, enter→pixel dell'hash del file da 1.118 byte è **83,099 s**: è una misura strumentata TCG, non il solo tempo kernel e non un PASS prestazionale. Non vengono rivendicati gli obiettivi di latenza del piano.

## Esito della sequenza VM sullo stesso artefatto

| Gate | Esito corrente |
|---|---|
| AppCryptex autentico live / Recovery ottica | PASS, 5 comandi per modalità, backing invariati |
| APFS sealed/fext/snapshot/firmlink authored live / Recovery ottica | PASS, **25 comandi per modalità**, backing invariati |
| Fusion authored live / Recovery ottica, primi run | **15 controlli positivi per modalità superati**, poi runner FAIL: attendeva errore filesystem invece del reale errore source-open su coppia invalida. Failure conservate; nessun PASS combinato inventato |
| HFS avanzato Recovery ottica | PASS, **30 comandi**, backing invariato |
| HFS avanzato live | **FAIL** dopo 12 comandi: hash del file nel journal partial-overlap non osservato entro 180 s; screenshot mostra comando ancora in esecuzione. Causa non risolta; nessun incremento del timeout e nessuna conclusione di hash errato. Backing invariato verificato separatamente |
| DMG Apple originali SF-Mono e NY, host | PASS, entrambi i modi manager, bytes pkg uguali al riferimento 7-Zip |
| DMG Apple originali SF-Mono e NY, live | PASS, 17 comandi inclusi verifica, hash pkg, pin, detach e negativo; backing invariato |

Il supervisore della sequenza termina **exit 1**, coerentemente con gli esiti falliti sopra. La correzione dell'aspettativa del runner Fusion non trasforma retroattivamente i run falliti in PASS. Il ritest negativo separato supera **4 comandi live + 4 Recovery**, backing invariati. Sono ricevute separate, non una singola esecuzione combinata pulita.

## Accettazione e consegna

Mancano ancora l'autenticazione/policy Apple del sigillo e la chiusura integrale delle varianti e dei gate del piano: corpus Fusion/snapshot/firmlink e HFS avanzato autentici, combinazioni residue container/NTFS, matrice installato/Recovery interna/trasporti/UI/fault/prestazioni. I test authored non sono rinominati corpus macOS. L'accettazione fisica è distinta e non simulata.

Non sono stati pubblicati release 10.3, video finale M8 o upload Drive: l'istruzione li subordina all'accettazione completa. Nessun deploy Vercel. Il checkpoint codice **`23fbe3a8b56704314d1513633495e8648347452b`** è pushato e verificato via API, clone indipendente, albero e fsck; la ricevuta è `private-backup/git-history/m8-fusion-seal-push.json`. L’eventuale commit successivo delle ricevute finali resta un **checkpoint del lavoro effettivo**, non il commit finale di release.
