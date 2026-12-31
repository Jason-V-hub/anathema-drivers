#!/bin/bash
# test_driver.sh: AnathemaIntelSpeed.cpp itself as a program on ../shared/test_iokit.h with made-up processors. Touches no register
# of this PC. test_mutants.py runs it with each rule taken out once.
set -euo pipefail
cd "$(dirname "$0")"
O=$(mktemp -d); trap 'rm -rf -- "$O"' EXIT
mkdir -p "$O/IOKit" "$O/pexpert"
for h in IOKit/IOLib.h IOKit/IOService.h IOKit/IOTimerEventSource.h IOKit/IOWorkLoop.h pexpert/pexpert.h; do : > "$O/$h"; done
sed 's/^    __asm__.*"cpuid".*/    fakeCpuid(leaf, r);/; s/^    __asm__.*rdtsc.*/    return fakeTsc();/; s/^    Speed s;$/public: &/' AnathemaIntelSpeed.cpp > "$O/driver.inc"
if grep -q __asm__ "$O/driver.inc"; then echo "an instruction of this PC is left in the test" >&2; exit 1; fi
${CXX:-clang++} -std=gnu++17 -g -O1 -w -DKERNEL -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-sanitize=vptr,function -I"$O" -I. -o "$O/t" test_driver.cpp
"$O/t"
