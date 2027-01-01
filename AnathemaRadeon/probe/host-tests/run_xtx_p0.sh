#!/bin/bash
# SPDX-License-Identifier: MIT
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
sed '/^#include </d' AnathemaRadeonP0.cpp > "$tmp/p0.inc"
flags=(-Wall -Wextra -Werror -DRADEON_P0_XTX_ONLY=1 -DRADEON_P0_APERTURE_ONLY=1)
"${CC:-cc}" -std=gnu11 "${flags[@]}" -c radeon_probe.c -o "$tmp/probe.o"
"${CXX:-c++}" -std=gnu++17 -fno-rtti -fno-exceptions "${flags[@]}" -I. -I"$tmp" host-tests/xtx_p0.cpp "$tmp/probe.o" -o "$tmp/p0"
"$tmp/p0"
if "${CXX:-c++}" -std=gnu++17 -DRADEON_P0_XTX_ONLY=1 -I. -I"$tmp" -fsyntax-only -o "$tmp/unsafe" host-tests/xtx_p0.cpp 2>"$tmp/err"; then
    echo 'Unsafe configuration compiled' >&2
    exit 1
fi
grep -q 'XTX P0 requires the aperture-only build' "$tmp/err"

"${CC:-cc}" -std=c11 "${flags[@]}" host-tests/xtx_runtime_db.c -o "$tmp/runtime-c"
"$tmp/runtime-c"
"${CXX:-c++}" -x c++ -std=c++17 "${flags[@]}" host-tests/xtx_runtime_db.c -o "$tmp/runtime-cpp"
"$tmp/runtime-cpp"

# Also parse the header without the optional harvest-table field.
"${CXX:-c++}" -std=gnu++17 -Wall -Wextra -Werror -x c++ -fsyntax-only -include xtx_sdma_status.h /dev/null

extra=()
if [[ -n ${ASIC_REG:-} ]]; then extra=(-DCHECK_GC -I"$ASIC_REG"); fi
"${CXX:-c++}" -std=gnu++17 "${flags[@]}" "${extra[@]}" host-tests/xtx_sdma_status.cpp "$tmp/probe.o" -o "$tmp/status"
"$tmp/status"
