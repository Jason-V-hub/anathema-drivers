#!/bin/bash
# build.sh QEMU-BUILD OUT-FOLDER: OUT/qemu-hd6000-3d = that finished QEMU build with our devices added (hd6000-3d, and bdw-engine for a build that has a simulated display card). Nothing in its tree changes: its own compile and link commands, with our objects
set -e
T=$(cd "$(dirname "$0")" && pwd); B=$(cd "$1" && pwd); O=$(cd "$2" && pwd); cd "$B"
nice -n 39 c++ -std=gnu++17 -g -O2 -Wall -Wno-unused-parameter -DHGT_GEN=8 -c "$T/sim.cpp" -o "$O/sim.o"
c=$(ninja -t commands libsystem.a.p/hw_misc_edu.c.o | tail -n 1)
s=$(grep -oE '[^ ]*hw/misc/edu\.c' <<< "$c" | tail -n 1)
for d in hd6000-3d bdw-engine; do x=${c//libsystem.a.p\/hw_misc_edu.c.o/$O/$d.o}; nice -n 39 bash -c "${x//"$s"/-I$T $T/$d.c}"; done
ninja -t compdb -x $(ninja -t rules | grep -i 'c.*_linker$\|c.*_LINKER_RSP$') | python3 -I -c '
import json, sys
c = [x for x in json.load(sys.stdin) if x["output"] == "qemu-system-x86_64"][0]["command"]; o = sys.argv[1]
assert " -o qemu-system-x86_64 " in c
print(c.replace(" -o qemu-system-x86_64 ", " -o %s/qemu-hd6000-3d %s/hd6000-3d.o %s/bdw-engine.o %s/sim.o " % (o, o, o, o)), "-lstdc++")' "$O" > "$O/link.sh"
grep -q hd6000-3d.o "$O/link.sh"
nice -n 39 bash "$O/link.sh"
strip -o "$O/qemu-hd6000-3d.s" "$O/qemu-hd6000-3d"; mv "$O/qemu-hd6000-3d.s" "$O/qemu-hd6000-3d"; sha256sum "$O/qemu-hd6000-3d"
