#!/bin/bash
# SPDX-License-Identifier: MIT
# Use the four scheduler functions verbatim, as in run_mes_gate.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -f "$tmp/close_scan.inc" "$tmp/close"; rmdir "$tmp"' EXIT
awk '
    /^(kill_heads|kill_scan|on_rings|xkpi_app_close)\(/ { print prev; copy=1 }
    copy { print }
    /^}/ { copy=0 }
    { prev=$0 }
' xkpi_sched.c > "$tmp/close_scan.inc"
"${CC:-clang}" -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Werror -UNDEBUG -g \
    -fsanitize=address,undefined -fno-sanitize-recover=all -I"$tmp" tests/close_scan.c -o "$tmp/close"
"$tmp/close"
