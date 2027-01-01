#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# CPU-only SDMA model. Each host process reads the existing C8 directory.
set -euo pipefail

if [[ $# != 2 || $1 != /* || ! -f $1 || ! -x $1 || $2 != /* || ! -d $2 ]]; then
    echo "Usage: $0 ABSOLUTE_HOST_DISCOVERY_EXECUTABLE ABSOLUTE_C8_DIRECTORY" >&2
    exit 2
fi
host=$1
images=$2

run_host() {
    # FD 3 sends stdout to the checker. Any stderr diagnostic fails the case.
    local diagnostics status=0
    diagnostics=$("$host" "$1" "$images" 2>&1 >&3) || status=$?
    if [[ $status != 0 || -n $diagnostics ]]; then
        printf '%s exited %s\n%s\n' "$1" "$status" "$diagnostics" >&2
        return 1
    fi
}

check() {
    local mode=dgpu-c8-model-$1 rc=-60
    if [[ $1 == start ]]; then rc=0; fi
    local summary="^CPU only: hw_init fixture $2, rc=$rc, $3 register events, $4 doorbells, ready=$5, copies=$6, rejected=$7, fini=0, unexpected=0$"
    run_host "$mode" 3>&1 | awk -v mode="$mode" -v summary="$summary" -v copies="$6" '
        /post-start/ {
            if (init || seen[$3]++) bad = 1
            if ($0 !~ /^CPU only: sdma[01] committed post-start IB, rejected 53 faults and duplicate, modeled 57344 guarded bytes and one private fence$/) bad = 1
            reports++
        }
        /Unexpected CPU|CPU model refused|comparison failed|xtx tt fail_at=/ { bad = 1 }
        /hw_init fixture/ {
            # On timeout the mock logger may leave its prefix on this line.
            if (!copies) sub(/^\?: \[drm\] \*ERROR\* /, "")
            if (++init != 1 || $0 !~ summary) bad = 1
        }
        /^CPU TT:/ {
            if (!init || ++tt != 1 || $0 != "CPU TT: 64 pages, 56 mapped, 8 guards absent, both pairs checked and released after halt") bad = 1
        }
        /Host C8:/ {
            if (!init || !tt || ++released != 1 || $0 != "Host C8: provider closed before SDMA consumed the private image, released once") bad = 1
        }
        /CPU discovery comparison/ {
            if (!released || ++passed != 1 || $0 != ("CPU discovery comparison passed (" mode ", pinned SDMA image, no hardware)")) bad = 1
        }
        END { exit (bad || reports+0 != copies || !init || !tt || !released || !passed) }
    ' || { echo "CPU-only SDMA model failed for $mode" >&2; exit 1; }
}

# Suffix       ID  events  doorbells  ready  copies  rejected mask
check stall0    1      40          1    0/0       0              0
check stall1    2      72          2    1/0       0              0
check start     3      72          2    1/1       2              0
check late-base 4      72          2    1/0       0              2
check late-rptr 5      72          2    1/0       0              2
check late-wptr 6      72          2    1/0       0              2
check late-route 7     72          2    1/0       0              2
echo "CPU-only SDMA model passed all seven cases"
