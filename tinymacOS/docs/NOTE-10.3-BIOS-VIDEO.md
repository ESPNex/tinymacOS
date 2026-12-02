# tinymacOS 10.3 / 31A1 — BIOS video fix (published pre-release note)

**Channel:** Developer Preview · pre-release  
**Published release:** [10.3-latest](https://github.com/ESPNex/tinymacOS/releases/tag/10.3-latest)  
**Media:** BIOS+UEFI optical ISO

## What changed

Fixed packed GOP framebuffer rendering on the BIOS/OpenDuet path. The SeaBIOS/OpenDuet framebuffer reported a 1280×800 mode with a 1280-pixel stride, 8-bit RGB masks, and no reserved byte. Treating those pixels as four-byte values caused the repeated, color-shifted image. The boot handoff now records the active bytes-per-pixel and the splash, firmware console, kernel console, compositor, and framebuffer mapping handle packed 24-bit scanout as well as 32-bit scanout. DISPI runtime modes remain 32-bit.

The firmware video diagnostic now reports the active pixel masks and framebuffer base/size to make future GOP mismatches observable.

## Verification

- `tests/test-gop-modes.sh` passes, including packed 24/32-bit mask, framebuffer-bound, RGB/BGR write, and stride checks.
- Native ISO build and dual BIOS+UEFI ISO packaging completed successfully.
- SeaBIOS/OpenDuet BIOS boot in QEMU reaches the readable tinymacOS account-creation screen at 1280×800; the repeated-color corruption is absent.
- This is a QEMU guest verification, not physical-GPU or hardware certification.
- Traceability note: the `local-10.3` JSON corpus audited for the release does not contain a machine-readable BIOS receipt tied to the released ISO SHA below. The BIOS result is recorded in this Markdown report; the underlying hash-linked raw receipt was not available in that corpus at audit time.

## Dual BIOS+UEFI ISO

`tinymacOS-10.3-x86_64-bios-uefi.iso`  
Size: 330,577,920 bytes  
SHA-256: `6578fcb72a715a79fb6b32abe6a4326386673f3bf257c919506bed77f126209d`

The ISO is a Developer Preview; Safari/WebKit is not included. It is published as a pre-release at https://github.com/ESPNex/tinymacOS/releases/tag/10.3-latest. The published asset digest matches the SHA-256 above. This documentation update does not change the ISO or claim physical-hardware certification.
