# Indice dei testi e delle evidenze PASS di M8 — 10.3 / 31A1

Data censimento: **2026-11-18**. Ambito: soltanto `/home/user/workspace/local-10.3/macroblocco-8/`.

## Esito della ricerca completa

L'indice machine-readable `text-pass-index-20261118.csv` censisce **2.520 file decodificabili come testo** trovati ricorsivamente in M8, esclusi soltanto il CSV stesso e questo rapporto riepilogativo per evitare autoreferenzialità. Include sorgenti, JSON, log, ricevute di pulizia, bozze release e stato aggiornato. Per ciascuno registra percorso relativo, byte originali, SHA-256 originale, righe decodificate, numero di righe con token PASS, righe con token FAIL/ERROR/INTERRUPTED e, dove disponibile, campo di stato JSON.

- **1.638 file** contengono almeno una riga con la parola `PASS`; sono 24.728 righe PASS letterali.
- **328 file** contengono almeno una riga con `FAIL`, `ERROR` o `INTERRUPTED`; sono 1.864 righe di questo tipo.
- Questi conteggi sono una ricerca testuale, **non** un conteggio di gate superati: un log può contenere sia PASS sia FAIL, descrivere tentativi precedenti, o riferirsi a una ISO differente. Usare il JSON/stato della ricevuta, il suo hash ISO e il rapporto del checkpoint per attribuire l'esito.

L'indice non estrae archivi binari `.tar.gz` né interpreta screenshot/media. I file di testo dentro i normali `.gz` sono stati inclusi dopo decompressione in memoria; gli hash restano quelli dei file archiviati originali. Nessun file di prova o log è stato cancellato.

## Evidenza corrente 10.3/31A1 — da tenere distinta dallo storico

- `STATUS-10.3-31A1.md`: identità/hashes e test mirati della candidata, limiti e stato corrente.
- `fresh-vm-60-20261118/acceptance-10.3-31A1/matrix-10.3-31A1.json`: matrice fresca incompleta; i suoi 61 gate non risultano accettati.
- `fresh-vm-60-20261118/acceptance-10.3-31A1/matrix-stop-user-redirect.json`: stop esplicito: 58/62 host PASS, 0 FAIL, 4 host non avviate, 0 guest avviati.
- `fresh-vm-60-20261118/acceptance-10.3-31A1/orchestrator.log` e `host-attempts/host-01/`: log e ricevute individuali della fase host; non costituiscono risultati guest.
- `fresh-vm-60-20261118/acceptance-10.3-31A1/foreground-test-10.3-foundation.log`: gate host foundation separato, exit 0; il log dichiara restanti gate ISO/guest/hardware pending.
- `retest-results-20261118/containers-installed-full-original-10.3.log` e `tinymacOS-10.3-build-31A1-showcase-720p.json`: risultati mirati separati. Il job installato/contenitori non va spacciato come il job guest della matrix fresca; lo showcase non è una prova di accettazione.

**Attenzione:** FINAL-02 storico e le campagne M8 precedenti mantengono la loro identità e stato; non sommare i loro PASS alla nuova matrix né trasferirli automaticamente all'hash 31A1.

## Rapporti testuali M8 da consultare per la descrizione funzionale

Questi sono i riepiloghi umani principali al livello radice; si devono leggere nella loro interezza insieme ai limiti, ai tentativi falliti e alle ricevute collegate:

- `M8-GATE-COMPLESSIVI-PRESTAZIONI.md` — esiti e limiti aggregati; separa gate software, prestazioni, corpus e hardware.
- `M83B7-DRIVER-APPLE-NTFS-REGRESSIONE.md` — checkpoint corrente M8.3b.7; risultati e regressioni, inclusi gate rimasti aperti.
- `M83-INTEGRATO-DRIVER-APPLE-CONTENITORI-NTFS.md` — integrazioni driver, Apple, contenitori e NTFS; distinguere i checkpoint progressivi.
- `M83B6-USB-EXECUTOR-INTEGRATO.md`, `M83B5-NAMESPACE-ABI-INTEGRATO.md`, `M83B2-GATE-PREEMPTION.md`, `M83B-LZFSE-LIFETIME.md`, `M83B-DECODIFICHE.md` — cronologia tecnica e PASS di componente, non prova della nuova matrix.
- `M8-APFS-AVANZATO.md`, `M8-HFS-JOURNAL-ALIAS.md`, `M8-FUSION-SIGILLO-CORPUS.md`, `M8-IMAGE4-AUTENTICO-LATENZA.md` — sottosistemi Apple avanzati, corpus, autenticazione e prestazioni; ciascun rapporto precisa ambito e build.
- `M8-PAGINAZIONE-APPLEDOUBLE.md`, `M8-REAL-APPLE-EXPORT.md`, `M8-NTFS-NAMESPACE-PUSH.md`, `M8-AVANZATE-CHECKPOINT-PIANO.md` — gate funzionali e ricevute; sono checkpoint diversi e non vanno fusi in un unico run.
- `PIANO-TEST-COMPLETO-10.3.md`, `SOTTOMACROBLOCCHI.md`, `PIANO.md`, `NEXT.md`, `VERIFICA-PARZIALE.md` — criteri/piani e aggiornamenti cronologici, con paragrafi storici esplicitamente annotati.

## Alberi di evidenza con ricevute PASS

Percorsi ricorsivi conservati sotto M8; il manifest o JSON specifico collega l'esito ai dettagli, ai log e spesso agli hash:

- `evidence-m8-overall/` — verifica aggregata, regressione host, guest, USB, performance, backup/export e metadati di build. In particolare `final-verification.json`, `artifact.json`, `host-coverage-after-fix.json` e sottodirectory di risultati.
- `evidence-m8-advanced/`, `evidence-m8-apfs-advanced/`, `evidence-m8-hfs-journal-alias/`, `evidence-m8-fusion-seal/`, `evidence-m8-image4-auth/` — risultati per i rispettivi checkpoint Apple/manager/corpus.
- `evidence-m83-unified/`, `evidence-m83-namespace/`, `evidence-m83b-1/`, `evidence-m83b-lzfse-lifetime/`, `evidence-m83b2-gate/`, `evidence-m83b7-current/` — driver, contenitori, ABI/namespace, decodifiche, lifetime e regressione integrata.
- `evidence-subblocks/`, `evidence-m8-real-apple-export/`, `evidence-m8-pagination-appledouble/`, `evidence-m8-ntfs-namespace/`, `evidence-m8-cache-repair/`, `evidence-m8-overall/` — sotto-gate e correzioni; conservano anche tentativi non riusciti ove indicato.
- `fresh-vm-60-20261118/acceptance-10.3-31A1/` — unica matrix fresca associata al candidato 31A1 in questo lavoro; parziale e interrotta prima dei guest.

Il CSV completo è la lista esaustiva dei file testuali e delle righe PASS. Per le affermazioni della release, preferire i rapporti riepilogativi sopra e citare solo esiti il cui artifact hash, comando e perimetro siano espliciti; mantenere le limitazioni accanto alla funzionalità descritta.
