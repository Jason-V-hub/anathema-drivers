#!/bin/bash
# SPDX-License-Identifier: MIT
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d "${TMPDIR:-/tmp}/xtx_vnode.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
trap 'exit 1' HUP INT TERM

flags=(-Wall -Wextra -Werror -UNDEBUG)
if [[ ${SANITIZE:-0} == 1 ]]; then
    flags+=(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi
"${CC:-cc}" -std=c11 "${flags[@]}" -c "$here/../../shared/fw_check.c" -o "$tmp/fw_check.o"
"${CXX:-c++}" -std=c++17 "${flags[@]}" "$here/xtx_vnode.cpp" "$tmp/fw_check.o" -o "$tmp/xtx_vnode"
"$tmp/xtx_vnode"

if [[ ${XTX_XNU:-0} == 1 ]]; then
    : "${XNU:?set XNU to an xnu source tree}" "${IOKIT_HEADERS:?set IOKIT_HEADERS}"
    cat > "$tmp/check.cpp" <<'CPP'
#include <xb/xtx_vnode.h>
void check_load(xtx_vnode::Source& source) {
    (void)xtx_vnode::load(source);
}
CPP
    # Keep libsa last so its machine headers do not shadow BSD's.
    inc=(-I"$here/.." -I"$here/../include" -I"$XNU/EXTERNAL_HEADERS" -I"$XNU/bsd" -I"$XNU/osfmk"
         -I"$XNU/libkern" -I"$XNU/iokit" -I"$XNU/pexpert" -I"$IOKIT_HEADERS" -I"$XNU/osfmk/libsa")
    clang++ -target x86_64-apple-macos12 -mkernel -nostdinc -fno-builtin -fno-common \
        -fno-asynchronous-unwind-tables -DKERNEL -DAPPLE -DNeXT -O2 -Wall -Werror -Wno-gnu-empty-struct \
        -fapple-kext -std=gnu++17 -fno-rtti -fno-exceptions -fno-use-cxa-atexit \
        -mllvm -disable-atexit-based-global-dtor-lowering "${inc[@]}" \
        -include "$here/../../portable/xnu_trap.h" -c "$tmp/check.cpp" -o "$tmp/check.o"
    test -s "$tmp/check.o"
fi
