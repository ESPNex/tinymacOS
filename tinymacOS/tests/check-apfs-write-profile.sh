#!/bin/bash
# Independent structural gate for the APFS write-profile fixture.
#
# The preflight test in tests/test-apfs-write-preflight.sh asserts what this
# repository's own reader thinks of the profile. That is circular on its own, so
# this script requires two third-party checkers to accept the same image first:
#
#   apfsck -cuw      linux-apfs/apfsprogs (reports, never repairs)
#   fsapfsinfo       libfsapfs (Joachim Metz), an unrelated implementation
#
# Neither is Apple's fsck_apfs, which is closed source and unavailable here. A
# green run is evidence of structural consistency by two independent readers,
# not an Apple certification. Missing checkers are a hard failure, never a skip:
# an unverified fixture must not be able to claim a clean profile.
#
# usage: check-apfs-write-profile.sh <image>
set -euo pipefail

image=${1:?usage: check-apfs-write-profile.sh <image>}
[ -f "$image" ] || { echo "FAIL missing fixture: $image" >&2; exit 1; }

APFSCK=${APFSCK:-apfsck}
FSAPFSINFO=${FSAPFSINFO:-fsapfsinfo}
status=0

for tool in "$APFSCK" "$FSAPFSINFO"; do
  command -v "$tool" >/dev/null 2>&1 || {
    echo "FAIL checker not installed: $tool" >&2
    echo "     apfsck: https://github.com/linux-apfs/apfsprogs" >&2
    echo "     fsapfsinfo: Debian package libfsapfs-utils" >&2
    exit 1
  }
done

echo "== apfsck -cuw $image"
if "$APFSCK" -cuw "$image"; then
  echo "PASS apfsck -cuw"
else
  echo "FAIL apfsck -cuw" >&2
  status=1
fi

echo "== fsapfsinfo $image"
if info=$("$FSAPFSINFO" "$image" 2>&1); then
  # The volume must also be the one the preflight test addresses by name.
  if grep -q 'Name.*: Test APFS' <<<"$info"; then
    echo "PASS fsapfsinfo (volume 'Test APFS')"
  else
    echo "FAIL fsapfsinfo: volume is not named 'Test APFS'" >&2
    status=1
  fi
else
  echo "FAIL fsapfsinfo" >&2
  echo "$info" | sed 's/^/     /' >&2
  status=1
fi

if [ "$status" -eq 0 ]; then
  echo "PASS independent checkers accept the write-profile fixture"
fi
exit "$status"
