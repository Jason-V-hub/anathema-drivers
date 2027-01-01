#!/bin/bash
# SPDX-License-Identifier: MIT
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d "${TMPDIR:-/tmp}/xtx-gc.XXXXXXXX")
trap 'rm -f "$tmp/probe.o" "$tmp/layout"; rmdir "$tmp"' EXIT
flags=(-Wall -Wextra -Werror -UNDEBUG -O1 -g -DRADEON_P0_XTX_ONLY=1 -DRADEON_P0_APERTURE_ONLY=1)
if [[ ${SANITIZE:-0} == 1 ]]; then
    flags+=(-fsanitize=address,undefined -fno-sanitize-recover=all)
fi
"${CC:-cc}" -std=gnu11 "${flags[@]}" -Iprobe -fsyntax-only tests/xtx_gc_layout_regs.c
"${CC:-cc}" -std=gnu11 "${flags[@]}" -c probe/radeon_probe.c -o "$tmp/probe.o"
"${CXX:-c++}" -std=c++17 "${flags[@]}" tests/xtx_gc_layout.cpp "$tmp/probe.o" -o "$tmp/layout"
"$tmp/layout"
