#!/usr/bin/env bash
# hosttest/build.sh OUT-DIR: builds losttest, which runs a Linux build of the patched NVK on NVClean's client code and clientcheck's model of the card.
# Usage afterwards: OUT-DIR/losttest libvulkan_nouveau.so
# MESA: the patched Mesa tree (its Vulkan headers). NV: NVIDIA's open modules, as for clientcheck. NVKTEST: nvktest.cpp, whose helpers and IOKit shim losttest takes over.
set -euo pipefail
: "${MESA:?}" "${NV:?}" "${NVKTEST:?}"
H=$(cd "$(dirname "$0")" && pwd); K=$(cd "$H/../../.." && pwd); T=$K/tools/clientcheck; O=$1; mkdir -p "$O/inc/mach"; O=$(cd "$O" && pwd)
while read -r h; do mkdir -p "$O/inc/${h%/*}"; echo '#include "kern.h"' > "$O/inc/$h"; done < "$T/headers"
for h in mach mach_time; do echo '#include "machshim.h"' > "$O/inc/mach/$h.h"; done
make -s -f "$K/build/nvos.mk" NV="$NV" OUT="$O" "$O/rm.o"
F=(-O1 -g -w -I"$O/inc" -I"$T" -I"$MESA/include" -DSTACK=65536 -std=gnu++17)
for f in gpusync gpulimit surffence; do nice -n 39 clang++ "${F[@]}" -c "$K/src/kext/$f.cpp" -o "$O/$f.o"; done
sed 's/^int main(/static int nvktest_main(/' "$NVKTEST" > "$O/nvktest-nomain.cpp"
nice -n 39 clang++ "${F[@]}" -DNVKTEST="\"$O/nvktest-nomain.cpp\"" -c "$H/losttest.cpp" -o "$O/losttest.o"
printf 'int smoke_main(int c, char **v) { (void)c; (void)v; return 1; }\n' > "$O/nosmoke.c"; clang -c "$O/nosmoke.c" -o "$O/nosmoke.o"
nice -n 39 clang -O1 -g -w -I"$MESA/include" -Dmain=nvkwork_main -c "$K/tools/nvk/work/nvkwork.c" -o "$O/nvkwork.o"
clang++ -rdynamic -o "$O/losttest" "$O"/{losttest,gpusync,gpulimit,surffence,rm,nosmoke,nvkwork}.o -lpthread -ldl
