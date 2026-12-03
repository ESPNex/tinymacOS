# APFS real-image independent oracle — baseline only

**Status: the original and disposable copy were inspected read-only. No APFS writer output or recovery transition has been tested.** The current transaction planner is not a complete CRUD writer, and this report must not be cited as proof of APFS write/recovery support.

## Fixture and pin

- Original: `/var/tmp/tmc-apfs-real-validation/UdifApfs.dmg`
- Disposable copy: `/var/tmp/tmc-apfs-real-validation/UdifApfs.write-copy.img`
- Both SHA-256: `6394338d63d493c58186fdf953471f72c576d27b41ac65a78413c537e220b715` (3,072,000 bytes)
- Public fixture repository: `jief666/hdimount_diskimage_test`, pinned commit `84d0dd2c2e3df9017ed895143e7d305d679aee27`.

## Independent reader

Used Debian `libfsapfs` utilities version `20240429` (`fsapfsinfo`), extracted locally under `/var/tmp/apfs-independent-checker` without installing system packages. The utility and shared-library Debian package hashes were:

- `libfsapfs-utils_20240429-1+b1_amd64.deb`: `c1416df471f2be8549ebc44e7199432523abdacd009d98d767e84f2d3b1088e1`
- `libfsapfs1t64_20240429-1+b1_amd64.deb`: `8fa8ded9ab7b0f06419d6acabc4eab723e74c19496cff584a4d4a23f7000c9e1`

`fsapfsinfo -f 1` independently recognized the container and its single `UdifApfs` volume (UUID `396a6368-09fa-41a6-92c0-677ad9de5f3b`); `fsapfsinfo -H` returned a 42-line file hierarchy. The source and copy hierarchy outputs were byte-identical. The independent output identifies the case-insensitive incompatibility feature and hard-link-map compatible feature.

The local writer preflight was separately run against the disposable copy with read callbacks and counting write/flush callbacks: it returned `FOREIGN_READ_ONLY` (`-3`) and called neither write nor flush. This image is **not eligible** for a writer-output test under the present supported profile.

## Six-volume public smoke image

An additional recent public release fixture was tested: `CrossDarwin/UniXNU_macOS`, release `test_27-apfs-smoke-1` (tag commit `bdc372103be17a3249dedcfa659a288fac475790`), asset `sheng-apfs-test_27-smoke.tar.zst`, archive SHA-256 `04c8426916ab316e43da0a064d1c286970f0711a3ff2feb87edb5bafde5e0bf5`. The expanded sparse `rootfs.img` is 4 GiB logical / about 612 KiB allocated, SHA-256 `a7aebe8bcec1deecf9ff685053978202cee97c3ec4ed21737ad852316cad7c81`; a separate sparse working copy at `/var/tmp/apfs-independent-checker/real-fixture/rootfs.write-copy.img` has the same hash. The release description says macOS `fsck_apfs` validated it; that claim was not rerun here.

Independent `fsapfsinfo 20240429` recognizes six volumes (Preboot, Data, System, VM, Update and Hardware); `-H` returns their hierarchy. The working copy's preflight also returns `FOREIGN_READ_ONLY` (`-3`) with zero write/flush callbacks, due to unsupported case-insensitive/volume-group feature combinations. The original and both working copies remain unmodified.

## What remains before a write/recovery oracle can pass

No old/new state was created on either copy, no crash was injected into a real-image commit, and no post-write `fsapfsinfo` readback exists. The internal CRUD/data/extent/OMAP/checkpoint coordinator and synthetic disk-backed readback are now tested, but a real-image oracle still requires an authorized disposable APFS image that passes the existing writer preflight. On that image, preserve and compare source/copy hashes, inject failure at every write/flush boundary, reopen with both the native reader and `libfsapfs`, and require the independent checker to see either the complete old state or complete new state. Never interpret this baseline-only check as write validation.

## Recheck during the 2026-11-18 writer work

The disposable copies were rehashed and inspected again with the extracted `libfsapfs` 20240429 reader. `UdifApfs.write-copy.img` still hashes to `6394338d63d493c58186fdf953471f72c576d27b41ac65a78413c537e220b715`; the six-volume `rootfs.write-copy.img` still hashes to `a7aebe8bcec1deecf9ff685053978202cee97c3ec4ed21737ad852316cad7c81`. The reader recognizes the first as one case-insensitive volume with the hardlink-map compatible feature and the second as a six-volume container. The current writer preflight again returned `FOREIGN_READ_ONLY` (`-3`) for both with zero write/flush callbacks. Therefore neither copy is a permitted writer fixture; no real-image write/recovery claim is made.
