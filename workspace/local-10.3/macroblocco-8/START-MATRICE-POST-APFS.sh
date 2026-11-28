#!/bin/bash
# Prepared only this turn. Fresh host+targeted guest stage, not full acceptance.
set -euo pipefail
BASE=$(cd "$(dirname "$0")/../../.." && pwd)
cd "$BASE/tinymacOS"
export TOOLROOT=/var/tmp/tmc-perimetro/toolroot
source tools/env.sh
export PATH=/usr/bin:/usr/sbin:$PATH
export PYTHONPATH=/usr/local/lib/python3.13/site-packages:/var/tmp/tmc-perimetro/python/lib/python3.13/site-packages${PYTHONPATH:+:$PYTHONPATH}
export TMC_FONT="$BASE/tinymacOS/assets/type.tfn"
export TMC_BUILD=/var/tmp/tmc-m8-apfs-next/build
exec python3 tests/run-m8-post-apfs-matrix.py \
 --iso "$TMC_BUILD/tinymacOS-10.2.6-x86_64.iso" \
 --iso-sha256 07ed34b235b5c5380836afee828618f21866fdd0b171653c8ec269fa7cdf7984 \
 --manager /var/tmp/tmc-m8-perf-apple/manager \
 --hfs /var/tmp/tmc-m8-apple-next \
 --apfs /var/tmp/tmc-m8-apfs-next/fixtures \
 --output "/var/tmp/tmc-m8-post-apfs-matrix-$(date +%Y%m%d-%H%M%S)"
