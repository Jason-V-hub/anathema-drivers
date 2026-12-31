#!/bin/bash
# SPDX-License-Identifier: MIT
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/c8-bridge.XXXXXXXX")
trap 'rm -f "$tmp/test"; rmdir "$tmp"' EXIT
export TMPDIR="$tmp"
flags=(-Wall -Wextra -Werror -UNDEBUG -pthread -O1 -g)
if [[ ${SANITIZE:-0} == 1 ]]; then
    flags+=(-fsanitize=address,undefined -fno-sanitize-recover=all)
fi
if [[ -n ${XTX_C8_DIR:-} ]]; then
    [[ $XTX_C8_DIR == /* ]] || { echo 'XTX_C8_DIR must be absolute' >&2; exit 2; }
    "${CC:-cc}" -std=c11 "${flags[@]}" -DXTX_LOCAL_PINS xtx_c8_bridge_test.c ../../shared/fw_check.c -o "$tmp/test"
    "$tmp/test" "$XTX_C8_DIR"
else
    "${CC:-cc}" -std=c11 "${flags[@]}" xtx_c8_bridge_test.c -o "$tmp/test"
    "$tmp/test"
fi
"${CXX:-c++}" -x c++ -std=c++17 -fno-rtti -fno-exceptions "${flags[@]}" xtx_c8_bridge_test.c -o "$tmp/test"
"$tmp/test"
