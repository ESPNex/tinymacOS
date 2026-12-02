# tinymacOS 10.3 / 31A1 — stato del candidato

## Build

È stata preparata e auditata la ISO UEFI candidata:

- `/var/tmp/tmc-10.3-build-31A1-output/tinymacOS-10.3-x86_64.iso`
- SHA-256: `cfa6bf46df88f9fb955868828b8e43d75a8d6ba428d11561f3edbf60ab940c3b`
- Audit indipendente: versione **10.3 / 31A1** confermata nei volumi live, installato e Recovery; font e kernel controllati.
- I controlli host già registrati (foundation, M0, localizzazione e NTFS) sono PASS. Non sono certificazione hardware.

La ISO BIOS+UEFI è stata ricreata con volume ID `TINYMACOS_10_3`; il catalogo El Torito contiene entry BIOS e UEFI. L'EFI.IMG è 128 MiB: `Ldsiz 0` è il valore xorriso previsto quando il campo legacy non può rappresentarne la dimensione, non è da solo prova di un errore (GNU xorriso documenta 0/1 come “fino alla fine del dispositivo”: https://www.gnu.org/software/xorriso/man_1_xorrisofs.html). SHA-256 dual-boot: `d251d6c934677c0383e6e018d21a810661fe0592365b42103b9bec5bf434e45e`. Tuttavia la ricevuta dice `boot_tested: false`, `matrix_tested: false`: non attribuire l'avvio BIOS+UEFI a questa ISO prima di provarla. La ISO UEFI-only sopra è quella associata ai test UEFI mirati.

## Test guest nuovi sul candidato

Tutti i riferimenti seguenti sono legati all’hash della ISO UEFI indicato sopra.

- **M0 UI fresh 10.3:** PASS in QEMU UEFI. Cinque controlli: account/Finder, testo e avviso di Time Machine, Monitoraggio Attività, Schermo, Recovery/Informazioni su con versione 10.3/31A1. La ricevuta indica `assertions_preserved: true`; esecuzione di sviluppo, non matrice esaustiva.
- **Fixture di installazione fresh:** preparata con esito positivo per il test installato; è setup/fixture, non un risultato di accettazione separato.
- **Job `containers-installed-full-original-10.3`: PASS**, test originale `image8_manager_guest.py`, assertions preservate, 66 comandi/check nella ricevuta, mode `installed-adapted`; gates: CONTAINER-01/02/03/05/06/07 e LIFE-01. Il suo scope dichiarato è M8.3b.1 (common + Apple core, file 4 MiB in ADC/zlib/bzip2/XZ/LZFSE UDIF) e M8.3b.2 (sorgente compressa annidata, parent pin e rollback del child corrotto). La ricevuta specifica **“not full M8 acceptance”**: non chiamare questo esito accettazione completa di M8 né completamento della suite globale. Nessun test hardware fisico.
- Un primo tentativo generico M0 aveva fallito il riconoscimento OCR di “Sessione locale” sulla schermata Finder; è stato lasciato distinto. Il successivo test M0 fresh, con il percorso UI appropriato e la stringa Recovery aggiornata a 10.3/31A1, è quello PASS elencato sopra.

Ricevute tecniche guest: `/var/tmp/tmc-10.3-validation/evidence/`. Log principali: `retest-results-20261118/m0-ui-fresh-10.3.log`, `fresh-install-fixture-10.3.log` e `containers-installed-full-original-10.3.log` sotto `workspace/local-10.3/macroblocco-8/fresh-vm-60-20261118/`.

## Showcase e Drive

- Video: `fresh-vm-60-20261118/retest-results-20261118/tinymacOS-10.3-build-31A1-showcase-720p.webm`
- 1280×720, 20 fps, 25,35 s, 507 frame decodificati; 9.723.761 byte.
- SHA-256: `c1acbe7c01eb13a5eecbf157d25bd33a3e8e3abdea0e5122d2324d9605bb9ba2`.
- Registrazione più recente: 58,95 s, 1280×720 a 20 fps, 1.179 frame; SHA-256 `f7db4bd580a84bcc4abc434429d57c92f00c1ebf204c7c423386fa133e4c0f1d`.
- Girato sulla ISO live reale sotto QEMU UEFI. Il mouse USB tablet è stato mosso realmente e il cursore nativo del guest è catturato nei frame QMP; il registratore non disegna né sovrappone un cursore. Le didascalie indicano versione/build, QEMU UEFI e risoluzione emulata 1280×800; Time Machine è descritto come snapshot locale, non backup esterno.
- Caricamento Drive verificato: [tinymacOS-10.3-build-31A1-showcase-720p.webm](https://drive.google.com/file/d/1RDU9NVTfpJDd4nduRYi6k8R2j7UEBtOm/view?usp=drivesdk), ID `1RDU9NVTfpJDd4nduRYi6k8R2j7UEBtOm`, 21.723.567 byte.
- Su richiesta, il file video non viene mantenuto nel workspace locale. Le versioni precedenti su Drive sono state spostate nel cestino; il link sopra punta alla versione corretta.

La ricevuta JSON locale dei metadati video è `retest-results-20261118/tinymacOS-10.3-build-31A1-showcase-720p.json`; contiene ancora il percorso d’uscita di registrazione temporaneo.

## Nuova matrix 10.3/31A1 (FERMATA prima della fase guest)

La campagna è stata preparata come **nuovo run separato**, senza riaprire né sovrascrivere FINAL-02 e senza ereditare i suoi PASS. La matrice definisce 61 gate; la fase host ha eseguito 58/62 suite prima che l'utente reindirizzasse il lavoro alla preparazione release. Su richiesta, il processo è stato fermato prima dei guest: 58 host PASS, 0 FAIL, 4 host non avviate, 0 guest avviati. Ricevuta: `fresh-vm-60-20261118/acceptance-10.3-31A1/matrix-stop-user-redirect.json`; log e tentativi restano in `fresh-vm-60-20261118/acceptance-10.3-31A1/`. La campagna non è completa; il job guest `containers-installed-full-original-10.3` non va confuso con il job mirato separato dello stesso nome riportato sopra. Non avviare una seconda fase guest o registrazioni post-matrix senza nuove istruzioni. Lo showcase già caricato su Drive è separato dalla matrix.

## Risultati storici non modificati

FINAL-02 resta **interrotto su richiesta utente**: 62/62 suite host PASS; 18 guest PASS, nessun FAIL prodotto, un job interrotto e 94 job non avviati. Non attribuire esiti ai 94 non partiti, non riprendere né dichiarare completato quel run. Questo stato è distinto dai nuovi test 10.3 sopra.

## Stato conclusivo

Esistono una ISO UEFI 10.3/31A1 auditata, test guest mirati nuovi con ricevute e una ISO dual-boot BIOS+UEFI ricostruita. Il warning `Ldsiz 0` è atteso per l'EFI.IMG 128 MiB, ma la specifica ISO dual-boot non è stata avviata (la ricevuta dichiara `boot_tested: false`). Il candidato **non è una release finale né certificata hardware**: FINAL-02 resta interrotto e la matrix fresca è incompleta; non attribuire un boot BIOS+UEFI non eseguito.

## Preparazione release — NO-GO attuale

Riletti i rapporti primari dei macroblocchi 1–7 e i rapporti/evidenze di M8. Preparati `NOTE-10.3-31A1-DRAFT.md` e `RELEASE-READINESS-10.3-31A1-DRAFT.md`, entrambi bozze non pubblicabili; struttura ispirata alle note e ai canali delle release precedenti. Il censimento completo dei testi e dei marcatori PASS è in `ISO-DESCRIPTION-EVIDENCE-INDEX-20261118.md` e `text-pass-index-20261118.csv`.

**Nessun commit finale, tag, push o release creati.** Blocca la pubblicazione l'accettazione incompleta: quattro host non avviate e nessun guest nella nuova matrix. Il warning `Ldsiz 0` non è un blocco di per sé; è invece da provare il boot BIOS e UEFI della stessa ISO dual-boot (ricevuta attuale `boot_tested: false`). I PASS mirati 31A1 e i PASS storici M8 restano separati. Il checkout candidate ha modifiche locali non committate; `git diff --check` è pulito. Qualunque successivo pacchetto release deve riferirsi all'esatto hash dell'ISO approvata.

Pulizia prudente: rimosso soltanto `__pycache__` rigenerabile di M8 (63.977 byte); ricevuta `workspace-cleanup-20261118.json`. Nessuna ricevuta o prova PASS/FAIL eliminata.
