#!/bin/bash
# bdw_dry.sh folder-with-look.txt-and-fence.txt [anfb flags] [us the panel is silent after power on]: builds and runs the dry run
set -e
real=$(cd "$1" && pwd); shift
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -r "$T"' EXIT
for f in IOKit/IOLib.h IOKit/IOMemoryDescriptor.h IOKit/IOBufferMemoryDescriptor.h IOKit/pci/IOPCIDevice.h IOKit/IOReturn.h IOKit/IOLocks.h IOKit/IOPlatformExpert.h libkern/OSAtomic.h IOKit/IOMessage.h IOKit/IOWorkLoop.h; do
	mkdir -p "$T/kit/${f%/*}"; : > "$T/kit/$f"
done
sed -n '1,/^#include "..\/shared\/pci_back.h"/p' hw_test.cpp | sed '$d' > "$T/stubs.h"
sed "s/^int main(/int twoPanels(/" idisp_bdw_two_test.cpp > "$T/two.h"
o="-std=gnu++17 -O1 -g -w -mno-red-zone -fsanitize=address,undefined -I$T -I$T/kit -I."
# shellcheck disable=SC2086
for f in harness/bdw_dry harness/bdw_dry_chip idisp idisp_edid idisp_gen9 idisp_panel; do
	nice -n 39 ${CXX:-c++} $o -c -o "$T/${f#*/}.o" $f.cpp & jobs="$jobs $!"
done
for j in $jobs; do wait "$j"; done
${CXX:-c++} -fsanitize=address,undefined -o "$T/dry" "$T"/*.o
[ -z "$KEEP" ] || cp "$T/dry" "$KEEP"
"$T/dry" "$real/look.txt" "$real/fence.txt" "$@"
