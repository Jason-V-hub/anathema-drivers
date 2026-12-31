#!/bin/bash
# histcheck: persist.cpp's record and history from boot to boot, on files in memory. usage: run.sh <output folder>. PERSIST=file tests another persist.cpp
# SPDX-License-Identifier: MIT
set -euo pipefail
T=$(cd "$(dirname "$0")" && pwd)
O=$1/histcheck
for h in IOKit/{IOLib,IOService}.h sys/{param,proc,vnode,vnode_if,fcntl,uio,errno,mount}.h kern/thread.h i386/machine_routines.h libkern/OSKextLib.h; do
	mkdir -p "$O/inc/${h%/*}"
	echo '#include "kernel.h"' > "$O/inc/$h"
done
c++ -std=gnu++17 -g -O1 -Wall -Wno-unused-parameter -Wno-unused-function -Wno-unused-variable -Wno-format -fsanitize=address,undefined -fno-sanitize-recover=undefined -DNVC_BUILD_ID='"0123456789ab"' \
	-DPERSIST="\"${PERSIST:-$T/../../src/kext/persist.cpp}\"" -I"$O/inc" -I"$T" -I"$T/../../src/kext" -o "$O/histcheck" "$T/histcheck.cpp"
ASAN_OPTIONS=detect_leaks=0 "$O/histcheck"
