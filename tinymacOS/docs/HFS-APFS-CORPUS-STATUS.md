# HFS/APFS corpus milestone — status

Integrated on `main` at base `06bd9bb` (staged with NTFS ADS changes). This records the read-only corpus/test milestone; no HFS/APFS implementation or writer was changed.

## Deliverables in this milestone

- `docs/HFS-APFS-CORPUS-PLAN.md` — redistribution rules, coverage targets, read-only acceptance gate, and explicit statement that this work does not authorize writes or choose HFS+/APFS implementation order.
- `tests/fixtures/hfs-apfs-corpus.json` — machine-readable inventory distinguishing authored synthetic suites from external samples and listing known coverage gaps.
- `tests/check-hfs-apfs-corpus.py` — offline validation of the ledger, artifact hashes/notices, and held candidates; it downloads nothing.
- `tests/test-hfs-real-corpus.sh` plus `tests/hfs_real_corpus_host.c` — sanitizer-backed read-only test for the included NPS real HFS+ sample, compared with Digital Corpora file hashes.
- `tests/test-apfs-external-candidate.sh` plus `tests/apfs_external_candidate_host.c` — external-only pinned APFS container check. It requires a supplied image path, never downloads a payload, and does not imply permission to redistribute.

One tightly scoped external fixture is now included: the 14 KiB gzip of NPS `image.gen1.dmg`, a raw 10 MiB, macOS-generated journaled HFS+ volume. The project notice records the Digital Corpora CC0 terms, NPS public-domain statement, exact upstream object metadata, measured hashes, and a read-only inventory review showing only system metadata/journal plus two synthetic text files. The upstream suffix is misleading: the bytes are not a UDIF container, and this is not DMG coverage. The candidate historical APFS repo remains pinned in an existing external harness, but its binary-artifact redistribution rights remain unresolved. Apple restore payloads remain external. The corpus now contains one approved genuine HFS+ sample, but the broader **HFS+/HFSX/APFS/UDIF coverage gate is not complete**; authored fixtures remain synthetic.

## Executed checks

All commands ran in `/home/user/workspace/tinymacOS-hfs/tinymacOS`.

| Command | Result | Scope note |
|---|---|---|
| `python3 tests/check-hfs-apfs-corpus.py` | PASS | 10 inventory suites, 7 gaps, 1 redistributable artifact approved; 1 external candidate held; no downloads |
| `PYTHONPATH=/var/tmp/tmc-test-python bash tests/test-ntfs-streams-independent.sh` | PASS | Reran on `main`; independent NTFS-3G stream oracle plus ADS read/write host tests; compiler emitted upstream/header warnings only |
| `PYTHONPATH=/var/tmp/tmc-test-python bash tests/test-foreignfs.sh` | PASS | Reran on `main`; FAT/NTFS/exFAT/TMCFS2 integration, independent fsck, partition-export and rollback tests; host only |
| `bash tests/test-hfs-real-corpus.sh` | PASS | Real macOS-generated NPS HFS+ volume; ASan/UBSan, root namespace and two file streams match independent DFXML MD5/SHA-1; source hash unchanged |
| `bash tests/test-apfs-external-candidate.sh /var/tmp/sheng-apfs-rootfs.img` | PASS | External real macOS-generated APFS container; ASan/UBSan, validation and six expected volume names/roles; SHA-256 unchanged; external asset still not approved for redistribution |
| `bash tests/test-hfs-journal.sh` | PASS | Authored HFS journal/replay cases, sanitizer builds, read-only source hash check |
| `bash tests/test-apfs-advanced.sh` | PASS | Authored APFS structural/sanitizer cases; not authentic Apple certification |
| `bash tests/test-apfs-fusion-seal.sh` | PASS | Authored Fusion/seal cases; external-pin data checks do not establish Apple signer/device trust |
| `bash tests/test-apfs-owner-index.sh` | PASS | Owner-index host/sanitizer tests |
| `PYTHONPATH=/var/tmp/tmc-test-python bash tests/test-image8-manager.sh` | PASS | DMG/UDIF/container/volume integration cases under UBSan/ASan; host-only test |
| `bash tests/test-hfs-alias.sh` | PASS for authored cases | O1/O2 and source hash checks passed; optional independent `mac_alias` oracle was **not run** because `TMC_ALIAS_REFERENCE_DIRECTORY` was not supplied |

`test-image8-manager.sh` initially stopped because Python module `lzfse` was absent. Installed the pinned test-only requirement from `tests/requirements-image-stream.txt` outside the workspace at `/var/tmp/tmc-test-python` and reran successfully. The optional dependency was not added to the product or repository.

These tests are host tests and use generated/authored fixtures. Their PASS results are not physical hardware certification, complete-format compatibility, real Mac formatter validation, or authorization to write HFS+/APFS. External authenticity tests (`test-apfs-authentic.sh`, `test-apfs-real-seal.sh`, and `test-image8-real-apple.sh`) were not run because their external corpora were not supplied.

## APFS candidate under review (not incorporated)

The GitHub release page labels `sheng APFS packaging fixture` **Pre-release**; it is recorded in the ledger as a pending candidate, not as a TinyMacOS stable release or approved corpus. I downloaded its 6.78 KiB archive to `/var/tmp`, verified the SHA-256 against the release page (`04c8426916ab316e43da0a064d1c286970f0711a3ff2feb87edb5bafde5e0bf5`), extracted the sparse APFS image outside the worktree, and verified its 4 GiB raw SHA-256 (`a7aebe8bcec1deecf9ff685053978202cee97c3ec4ed21737ad852316cad7c81`). The read-only sanitizer test passed container validation and enumerated Preboot, Data, System, VM, Update, and Hardware; the image hash stayed unchanged. The release describes an empty System/Data group and says it contains no macOS system files and passed `fsck_apfs`. The source repository has a BSD-2-Clause-Patent license, but I did not find a clear asset-specific statement that the generated image data is covered. I therefore did **not** copy it into the repository or approve redistribution; this APFS case remains external-only and has no file-content coverage.

## Remaining gate items

1. Resolve artifact-level license/permission and provenance for the APFS candidate (and any further APFS or DMG corpus) before redistribution.
2. Add approved samples only with immutable source revisions, hashes, notices, reproducible retrieval/generation, and independent expected manifests.
3. Obtain authentic HFS+/HFSX and independently validated DMG/UDIF cases; expand authentic APFS coverage without treating synthetic layouts as equivalent.
4. Run optional independent HFS alias oracle and external authentic APFS suites when licensed or otherwise authorized fixtures are available.
5. Review coverage and only then define separate write implementation and fault/crash/remount acceptance criteria.
