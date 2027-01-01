#!/bin/bash
# SPDX-License-Identifier: MIT
set -euo pipefail
cd "$(dirname "$0")"
probe=${1:-../probe}
tmp=$(mktemp -d)
trap 'rm -f "$tmp/check"; rmdir "$tmp"' EXIT
flags=(-std=gnu11 -Wall -Wextra -Werror -UNDEBUG)
if [[ ${SANITIZE:-0} == 1 ]]; then
    flags+=(-fsanitize=address,undefined -fno-sanitize-recover=all)
fi
check_identity_mode() {
    "${CC:-cc}" "${flags[@]}" "$@" -I"$probe" \
        xtx_identity_test.c "$probe/radeon_probe.c" -o "$tmp/check"
    "$tmp/check"
}
check_identity_mode -URADEON_P0_APERTURE_ONLY
check_identity_mode -DRADEON_P0_APERTURE_ONLY=1
# Also check the XTX result layout. Legacy external headers lack this flag.
if [[ $# == 0 ]] || grep -q has_harvest_table "$probe/radeon_probe.h"; then
    check_identity_mode -DRADEON_P0_APERTURE_ONLY=1 -DRADEON_P0_XTX_ONLY=1
fi
