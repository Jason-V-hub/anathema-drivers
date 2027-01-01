#!/bin/bash
# cuts what lock_watch.h runs out of AnathemaFB.cpp ($2, default the one here), into the folder $1
set -e
cd "$(dirname "$0")"
: > "$1/lock_parts.inc"
for f in hardwareSleep hardwareWake dropPicture displayPower; do
	sed -n "/^void AnathemaFB::$f(/,/^}/p" "${2:-AnathemaFB.cpp}" > "$1/lock_one.inc"
	[ -s "$1/lock_one.inc" ] || { echo "lock_watch: no $f in AnathemaFB.cpp"; exit 1; }
	cat "$1/lock_one.inc" >> "$1/lock_parts.inc"
done
# as much of IOKit as hw_intel.cpp touches: hw_test.cpp's
sed -n '/^#define CHECK/,/^#include "..\/shared\/pci_back.h"/p' hw_test.cpp | sed '$d' > "$1/hw_kit.inc"
grep -q 'struct IOSimpleLock' "$1/hw_kit.inc" || { echo "lock_watch: no IOKit in hw_test.cpp"; exit 1; }
