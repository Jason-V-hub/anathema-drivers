#!/bin/bash
# SPDX-License-Identifier: MIT
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -f "$tmp"/{test,diag_branch.inc}; rmdir "$tmp"' EXIT
# Build the same diagnostic branch against a minimal IOService stand-in.
sed -n '/const DiagGPU gpu = diagGPU/,/^	}$/p' AnathemaFB/AnathemaFB.cpp > "$tmp/diag_branch.inc"
for src in AnathemaFB/navi31_test.cpp tests/gpu/{gpu,probe,sdma,discovery}_test.cpp; do
    "${CXX:-c++}" -std=gnu++17 -Wall -Wextra -Werror -I. -I"$tmp" "$src" -o "$tmp/test"
    "$tmp/test"
done
"${CC:-cc}" -O1 -Wall NVClean/tools/hostcheck.c -o "$tmp/test"
"$tmp/test"
