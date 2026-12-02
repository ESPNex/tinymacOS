# NPS HFS Journal Test image notice and provenance

This fixture is the compressed byte-for-byte copy of `image.gen1.dmg` from the Digital Corpora NPS test image `nps-2009-hfsjtest1`. Despite the upstream `.dmg` suffix, the downloaded bytes are a raw 10 MiB HFS+ volume (signature `H+` at byte 1024), not a UDIF/koly DMG container. Do not count this artifact as UDIF coverage.

## Source and permission basis

- Exact source object: <https://digitalcorpora.s3.amazonaws.com/corpora/drives/nps-2009-hfsjtest1/image.gen1.dmg>
- Dataset description: <https://digitalcorpora.org/corpora/disk-images/> (NPS test disk images section)
- Terms: <https://digitalcorpora.org/about-digitalcorpora/terms-of-use/> (original site content is CC0; material that explicitly claims copyright is excluded)
- The dataset page describes NPS-created data in the NPS Test Disk Images as public domain and free of copyright restrictions, while warning that some images may contain separately copyrighted material.
- Object listing observed: last modified `2020-11-21 11:08:29`, size `10 MB`; S3 ETag `0961f02d76ccdb70bf957a2dd9c33fe8-2` (multipart ETag, **not** treated as an MD5 checksum).
- The HFS+ tree was read-only enumerated for this review. It contains `.fseventsd` generated metadata (two event-log files and a UUID), the HFS journal and journal-info block, an empty `.Trashes` directory, and the two NPS synthetic test text files `file1.txt` and `file2.txt`. No operating-system binaries or third-party documents were found in the file tree. NPS describes this specific image as a minimal journaled-HFS test case, not a user disk.

On that documented basis and after the above content-scope review, this specific fixture is included under the Digital Corpora CC0 terms / NPS public-domain statement. This is a project provenance assessment, not legal advice; the page's third-party-content exception remains applicable if the corpus changes.

## Hashes and expected data

The upstream page supplies an XML file listing and per-file MD5/SHA-1 values, but no SHA-256 for the whole image. The SHA-256 values below were measured on download and are now pinned in this repository; they identify the bytes used here, not a separately published upstream checksum.

- Raw image size: `10485760` bytes
- Raw image SHA-256: `beb7795dd6d1a5319f9c20101855ffff9665fcc11c6b23de822d50c0d1e388ee`
- Gzip (`gzip -9 -n`) size: `14134` bytes
- Gzip SHA-256: `32af611aab60a266293c20a555de08d11e6371205ff5b6187600ecfb06b9cacc`
- `file1.txt`: 28 bytes; Digital Corpora XML MD5 `fdb2cbe03eadd06158b0d3acd17d62aa`, SHA-1 `bc4eb9fa980cb82808292e47f023874b8e63d068`; expected current contents `New file 1 contents - snarf\n`.
- `file2.txt`: 23 bytes; Digital Corpora XML MD5 `476b30654f28faa9c46f5876c9d1ae5b`, SHA-1 `d1d2a3107039298f5e70c1699d36d1d37bf66b20`; expected contents `This is file 2 - snarf\n`.

The NPS corpus narrative says the prior `file1.txt` content (`This is file 1 - snarf`) can be recovered from the HFS journal. This test verifies the current file contents and authentic HFS+ structure; it does not assert journal recovery of that historical version. The current reader test is read-only and not an HFS+ write test.
