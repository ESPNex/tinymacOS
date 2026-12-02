# HFS+/APFS/DMG corpus and test gate

Status: planning and read-only test-hardening milestone. No HFS+/APFS write path is authorized by this document.

## Redistribution and provenance rules

1. A binary image may be checked into this repository or redistributed only when the exact artifact has a recorded source, immutable revision or source-generation procedure, SHA-256, applicable license/permission, and a human-readable notice. A repository-level license is not assumed to license third-party payloads embedded in test images.
2. Apple OS/recovery/install images, personal disk images, encrypted images, and samples whose rights cannot be established stay external. Tests must require an explicit external corpus path and verify immutable hashes before consuming them; downloads are not silently checked in.
3. Generated structural fixtures are useful test inputs, but are labeled **authored synthetic fixtures**. They do not demonstrate that macOS produced the volume, that an independent formatter accepts it, or that the parser handles every real-world layout.
4. Every expected result must come from a separately recorded oracle: documented format invariants, an independent implementation/tool, or an immutable known-good manifest. A fixture generator and the parser under test cannot be the only oracle for the same assertion.
5. All reader tests hash input images before and after and must demonstrate no mutation. Any later write work needs disposable copies, fault-injection/crash tests, independent remount/readback and filesystem-checker evidence, and explicit scope limits.

## Coverage ledger

The JSON companion `tests/fixtures/hfs-apfs-corpus.json` is the machine-readable inventory. Current in-repo generated suites cover selected structural and corruption cases; the ledger marks their origin as synthetic. One small NPS HFS+ journal test volume is included after artifact-level provenance, terms and file-tree review; see its notice. Existing externally sourced APFS images are not approved for redistribution because artifact-level rights have not been established. No authentic HFSX, broad HFS+ corpus, or genuine UDIF/DMG-container corpus has been approved for redistribution.

Coverage to establish before write implementation:

- **Containers:** raw and partitioned images; UDIF/DMG raw, ADC and zlib; single- and multi-segment images; bounds, overlap, checksums and malformed maps.
- **HFS+:** HFS+ and HFSX case rules; catalog/extents/attributes B-trees; journal clean/dirty/replay and malformed journal; forks/resource forks, hard links, symlinks, aliases, Unicode normalization, compression, sparse/extents and metadata edge cases.
- **APFS:** container superblock/checkpoints/object maps; multiple volumes and roles; case modes; snapshots; clones/extent sharing; xattrs/resource forks/compression; encryption (read-only refusal/unlock semantics only where safely supported); Fusion and sealed-volume metadata; bad checksums, stale checkpoints, truncated/overlapping structures.
- **Negative and safety:** hostile lengths/counts/offsets, integer overflow, cycles/depth, unknown versions/features, truncated records, deterministic refusal, bounds safety, and proof source bytes remain unchanged.
- **Independent validation:** record tool/version and exact command/output/hash for each real formatted sample; compare directory trees and file contents, including Unicode, links and forks, rather than treating a successful mount as sufficient.

## Read-only milestone acceptance

- The corpus ledger has no artifact in a `redistributable` state without all required license/provenance fields and a verified SHA-256.
- Synthetic and authentic cases are distinguished in test output and reports.
- Every in-repo HFS/APFS/DMG suite is reproducible from a clean checkout with documented dependencies; external-only tests skip/fail clearly when corpus inputs are absent rather than fetching unreviewed payloads.
- Relevant tests pass under sanitizers and check input hashes are unchanged.
- A coverage report lists gaps and does not claim full HFS/APFS compatibility, Apple certification, secure-boot trust, or hardware validation.

Only after this gate is reviewed should a separate decision define the first write target and write acceptance criteria. This milestone does not choose an implementation order between HFS+ and APFS.
