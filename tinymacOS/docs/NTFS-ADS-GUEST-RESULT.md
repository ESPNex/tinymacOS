# Prova guest NTFS ADS — risultato

**Esito: PASS in QEMU**, limitato al percorso guest live/Terminale su un disco NTFS temporaneo.

- Branch: `feature/ntfs-ads-write`
- QEMU: `10.0.13`
- ISO di test (build fresca dal checkout con le modifiche ADS): `/var/tmp/tmc-ads-guest-build/tinymacOS-ntfs-ads-qa.iso`
- SHA-256 ISO: `4fa610a222c63dfd18da7f6e3913f80ad247ddabad1939e8a66075757ab17e05`
- Risultato dettagliato: `/var/tmp/tmc-ntfs-ads-write-guest-f1niukdq/result.json`

## Verifiche eseguite nel guest

Con Terminale e il percorso reale dei volumi/file descriptor:

1. Letto il data stream principale `carrier.bin`.
2. Letto un ADS esistente `carrier.bin:note`.
3. Sovrascritto `:note` tramite redirezione `echo ... > ...`; `$?` guest ha restituito `0` e il contenuto aggiornato è stato letto di nuovo.
4. Creato `:guest-write` tramite la stessa interfaccia; `$?` guest ha restituito `0` e il contenuto è stato riletto.
5. Riletto il data stream principale, rimasto invariato.

Dopo lo spegnimento, `ntfscat` indipendente ha verificato i byte dei tre stream direttamente sull’immagine NTFS:

| Stream | Byte | SHA-256 |
|---|---:|---|
| `carrier.bin` (data stream principale) | 30 | `10f8a21a7166fa621773c4456dda752d73f38060d568453f5dbb3d14b1d0490d` |
| `carrier.bin:note` | 22 | `788974dc20adc673bf9aadebda9037819534832d86fc3b8888b7c4b838e2b733` |
| `carrier.bin:guest-write` | 18 | `5a222bb7e4f97df22b6b7c1204e0d676633607a39d33ca02e3c87297d6cedc59` |

Il controllo indipendente `ntfsresize -i -f` è passato. La SHA-256 del settore MBR è rimasta identica (`2d7e043917e69c64b8b1bb36f22e49abf1c6d4a412c1dccdd1b7626eed56bc8d`). Il disco guest era usa-e-getta; non sono stati collegati dischi dell’utente.

Questa è prova software **QEMU**, non certificazione hardware, Windows reale o prontezza al rilascio. ISO e disco di test sono artefatti temporanei fuori dal repository.