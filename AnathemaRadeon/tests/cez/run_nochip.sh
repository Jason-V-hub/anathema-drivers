#!/bin/bash
# SPDX-License-Identifier: MIT
# cez_mac.c (cezmac, the programs inside macOS) in a Mac without the chip, on a Linux host: every test has to say so and
# end with 1. "double" once wrote to address 0 there, and macOS filed a crash report for it and one for the sudo before it.
#   tests/cez/run_nochip.sh DRMKMOD OUT
set -euo pipefail
drm=$(cd "${1:?usage: run_nochip.sh DRMKMOD OUT}" && pwd)
mkdir -p "${2:?usage: run_nochip.sh DRMKMOD OUT}"; out=$(cd "$2" && pwd)
cd "$(dirname "$0")"
${CC:-clang} -g -w -pthread -D__APPLE__ -D__user= -isystem nochip \
  -idirafter "$drm/include/uapi/drm" -o "$out/cezmac" cez_mac.c cez_progs.c
ulimit -c 0
names=$(sed -n '/ tests\[\] = {/,/^};/p' cez_progs.c | sed '/^#ifndef __APPLE__/,/^#endif/d' | sed -n 's/^\t{ "\([a-z0-9]*\)", t_.*/\1/p')
n=0 bad=0
for t in $names; do
  for how in none refused; do
    rc=0; text=$(NOCHIP=$how timeout 20 "$out/cezmac" "$t" 2>&1) || rc=$?
    n=$((n + 1))
    if [ $rc != 1 ] || [ "$(grep -c 'needs the driver' <<<"$text")" != 1 ]; then echo "FAILED  cezmac $t, service $how: ended with $rc"; bad=1; fi
  done
done
[ $n -ge 100 ] || { echo "only $n runs: the list of tests was not found"; exit 1; }
[ $bad = 0 ] && echo "cezmac without the chip: $n runs say so and fail"
exit $bad
