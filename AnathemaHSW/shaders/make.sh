#!/bin/bash
# make.sh ELK_ASM LINUX_KERNEL: writes hgt_kernels.h and hgt_kernels8.h. ELK_ASM: Mesa's assembler for old Intel chips (src/intel/compiler/elk,
# meson -Dtools=intel -Dintel-elk=true). LINUX_KERNEL: i915's gt/hsw_clear_kernel.c. Without it only the
# Gen8 header is made. Needed only when a shader changes.
set -e
cd "$(dirname "$0")"; T=$(mktemp -d); O=../hgt_kernels.h
one(){ "$1" -g ${GEN:-hsw} -t c_literal "$2" -o "$T/x"; echo "static const uint32_t $3[] = {"; grep -E '^\s0x' "$T/x"; echo "};"; }
cat clear8_slm.asm clear8.asm > "$T/s"
{ echo "// Programs for Broadwell's execution units: made by shaders/make.sh, don't edit. SPDX-License-Identifier: MIT"
echo "#pragma once"
echo "#include <stdint.h>"
echo "// shaders/clear8.asm"; GEN=bdw one "$1" clear8.asm kClear
echo "// shaders/clear8_slm.asm and clear8.asm"; GEN=bdw one "$1" "$T/s" kClearSlm; } > ../hgt_kernels8.h
cat look8.asm look8_end.asm > "$T/s"; cat look8.asm look8_slm.asm look8_end.asm > "$T/s2"
{ echo "// Test programs for Broadwell's execution units (bdw-marks): made by shaders/make.sh, don't edit. SPDX-License-Identifier: MIT"
echo "#pragma once"
echo "#include <stdint.h>"
echo "// shaders/look8.asm and look8_end.asm"; GEN=bdw one "$1" "$T/s" kLook
echo "// shaders/look8.asm, look8_slm.asm and look8_end.asm"; GEN=bdw one "$1" "$T/s2" kLookSlm; } > ../tests/marks_kernels8.h
rm "$T/s2"; cat clear8_slm.asm clear8.asm > "$T/s"
[ -n "$2" ] || { rm "$T/x" "$T/s"; rmdir "$T"; echo "only the Gen8 header was made: no LINUX_KERNEL given" >&2; exit; }
{ echo "// Programs for Haswell's execution units: made by shaders/make.sh, don't edit. SPDX-License-Identifier: MIT"
echo "#pragma once"
echo "#include <stdint.h>"
echo "// shaders/clear.asm"; one "$1" clear.asm kClear
cat clear_slm.asm clear.asm > "$T/s"
echo "// shaders/clear_slm.asm and clear.asm"; one "$1" "$T/s" kClearSlm
echo "#ifdef HGT_TESTS"
echo "// From Linux's i915, gt/hsw_clear_kernel.c (source: shaders/clear_kernel/hsw.asm). Copyright (c) 2020 Intel Corporation; MIT, notice in hgt.cpp"
echo "static const uint32_t kGrfFill[] = {"; grep -E '^\s0x' "$2"; echo "};"
for k in slm_fill:kSlmFill slm_look:kSlmLook grf_look:kGrfLook arf_fill:kArfFill arf_look:kArfLook urb_fill:kUrbFill urb_look:kUrbLook copy:kCopy sum:kSum fill:kFill spin:kSpin child:kChild relay:kRelay curbe:kCurbe push:kPush end:kEnd vertex:kVertex; do
	echo "// shaders/${k%:*}.asm"; one "$1" ${k%:*}.asm ${k#*:}
done
for k in early::child:kEarly spawn:rest:end:kSpawn spawn:rest:fill:kSpawnFill spawn:rest:vertex:kSpawnVertex; do
	IFS=: read -r a m b n <<< "$k"; cat $a.asm ${m:+$m.asm} $b.asm > "$T/s"; echo "// shaders/$a.asm, ${m:+$m.asm, }$b.asm"; one "$1" "$T/s" $n
done
echo "#endif"; } > $O
rm "$T/x" "$T/s"; rmdir "$T"
