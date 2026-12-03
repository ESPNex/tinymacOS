#!/bin/bash
# M8.1 host integration gate; not a guest/physical-device/IRQ/scheduler claim.
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ -n ${TMC_M81_WORK:-} ]];then
 D=$(realpath -m "$TMC_M81_WORK")
 case "$D/" in "$PWD/"*|/home/user/*) echo 'Keep disposable fixtures outside the persisted workspace.' >&2;exit 2;; esac
 mkdir -p "$D"
else
 D=$(mktemp -d /var/tmp/tmc-manager8-XXXXXXXX);trap 'rm -rf "$D"' EXIT
fi
mkdir -p "$D/source"
printf 'IMAGE8_ISO_CONTENT\n' > "$D/source/proof.txt"
xorriso -as mkisofs -quiet -o "$D/test.iso" "$D/source"
python3 tests/make-image8-manager-fixtures.py "$D"
python3 tests/make-image-container-fixtures.py "$D"
for mode in raw adc;do for v in 1 2;do printf '._double-%s-v%s.img\tdouble\n' "$mode" "$v" >> "$D/manager-cases.tsv";done;done
for kind in version duplicate data-entry bounds overlap map;do printf '._double-bad-%s.img\tdouble-corrupt\n' "$kind" >> "$D/manager-cases.tsv";done
printf '._double-missing.img\tdouble-missing\n' >> "$D/manager-cases.tsv"
for set in set-first.dmg set-last.dmg legacy.001.dmg set-resource.dmg set-binary.dmg;do printf '%s\tsegments\n' "$set" >> "$D/manager-cases.tsv";done
for image in ndif-raw.bin ndif-adc.bin ndif-raw-single1.bin ndif-raw-single2.bin ndif-adc-single1.bin ndif-adc-single2.bin;do printf '%s\tndif\n' "$image" >> "$D/manager-cases.tsv";done
for image in ndif-single-bad-{duplicate,overlap,bounds,version}.bin ndif-macbinary1-bad-{reserved,bounds,map}.bin ndif-macbinary-modern-bad-crc.bin;do printf '%s\tcorrupt\n' "$image" >> "$D/manager-cases.tsv";done
for image in ndif-{raw,adc}-macbinary{1,3}.bin ndif-{raw,adc}-secondary.bin;do printf '%s\tndif\n' "$image" >> "$D/manager-cases.tsv";done
python3 tests/make-ntfs-advanced-fixtures.py "$D/ntfs"
printf 'ntfs/advanced.ntfs\tntfs\nntfs/fragmented-mft.ntfs\tntfs\n' >> "$D/manager-cases.tsv"
python3 tests/make-apple-volume-fixtures.py "$D"
printf 'hfsplus.img\thfs\nhfsx.img\thfs\napfs.img\tapfs\napfs-branch.img\tapfs\nhfs-dirty.img\tcorrupt\napfs-bad-checksum.img\tcorrupt\n' >> "$D/manager-cases.tsv"
python3 tests/make-image-stream-volume.py "$D/bulk"
for codec in adc zlib bzip xz lzfse;do printf 'bulk/%s.dmg\tbulk\n' "$codec" >> "$D/manager-cases.tsv";done
python3 tools/build-image-codecs.py "$D"
for mode in ubsan-stack asan-memory;do
 flags=(-fsanitize=undefined -fno-omit-frame-pointer);stack=(arch/image_stack.S)
 if [[ $mode == asan-memory ]];then flags+=(-fsanitize=address -DIMAGE8_HOST_ASAN);stack=();fi
 gcc -O1 -g -fno-builtin -ffunction-sections -fdata-sections -fno-pie -no-pie -Iinclude -Iarch "${flags[@]}" tests/image8_manager_host.c storage/image8.c storage/image_set.c storage/image_checksums.c storage/image_codecs.c storage/image_stream.c storage/iso9660.c storage/hfs.c storage/apfs.c storage/apple_unicode.c storage/apple_compression.c storage/foreignfs.c storage/tmcbfs2.c tests/fs_names_host_alloc.c storage/fs_names.c storage/apple_unicode.c storage/partition.c fs/fs_contract.c storage/maintenance.c crypto/sha256.c kernel/string.c "${stack[@]}" "$D/k-image-codecs.o" -Wl,--gc-sections -o "$D/$mode"
 while IFS=$'\t' read -r name kind;do
  echo "CASE $mode $name $kind"
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/$mode" "$D/$name" "$kind"
 done < "$D/manager-cases.tsv"
done
# Codec dependencies are pinned freestanding uninstrumented objects. ASan
# exercises memory ownership on the ordinary stack; UBSan exercises actual
# image_stack.S and checks that backing reads execute on the retained stack.
