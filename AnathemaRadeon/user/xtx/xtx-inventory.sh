#!/bin/sh
# SPDX-License-Identifier: MIT
# Read-only inventory. No direct config file access, BAR mappings or user clients.
export LC_ALL=C
os=$(uname -s) || exit 1
version=$(uname -r) || exit 1

if [ "$os" = Darwin ]; then
    command -v ioreg >/dev/null || { echo 'ioreg unavailable' >&2; exit 1; }
    # Keep only selected scalar properties. A failed producer must not
    # turn a partial tree into a successful report, even without pipefail.
    report=$(
        { ioreg -l -w 0 2>/dev/null && printf '\nXTX_INVENTORY_END\n'; } |
        awk -F'"' '
        function emit(    parent) {
            if (kind=="pci" && display) {
                owner[col] = ++cards
                print "pci display-" cards
            } else if (kind=="radeon") {
                parent = owner[col-2]
                print "radeon " driver " parent=" (parent ? "display-" parent : "unknown")
            } else return
            printf "%s", fields
            ++rows
        }
        /^XTX_INVENTORY_END$/ { complete++; next }
        /^[ |]*[+]-o / {
            emit()
            previous=col
            col = index($0,"+-o ")-1
            if ((!nodes && col) || col%2 || col>previous+2) {
                for (k in owner) delete owner[k]
                partial=1
            }
            ++nodes
            for (k in owner) if (k+0 >= col) delete owner[k]
            kind=""; fields=""; display=0
            for (k in seen) delete seen[k]
            if ($0 ~ /<class IOPCIDevice,/) kind="pci"
            if ($0 ~ /<class AnathemaRadeon(P0)?,/) {
                kind="radeon"
                driver = ($0 ~ /<class AnathemaRadeonP0,/) ? "AnathemaRadeonP0" : "AnathemaRadeon"
            }
            next
        }
        kind && $1 ~ /^[ |]*$/ && length($1)==col+6 {
            key=$2
            if (kind=="pci") {
                if (key !~ /^(vendor-id|device-id|subsystem-id|subsystem-vendor-id|revision-id|class-code)$/) next
                if (NF!=3 || $3 !~ /^ = <[0-9a-fA-F]+>$/ || length($3)!=13) next
                if (key=="class-code" && $3 ~ /0300>$/) display=1
            } else {
                if (key !~ /^(PCIDevice|BAR0Bytes|VRAMMiB|DiscoverySource|DiscoveryBlocks|DiscoveryDies|DiscoveryTableVersion|HarvestTable|ProfileIssue|ProfileHWID|OffscreenGuard|BlankingSnapshot|DisplayClocks|IOMMUParentProperty|Result|SDMA0Discovery|SDMA1Discovery|IPSummary|Versions|ProbeMode|EarlyResult|EarlyGuard|DelayedResult|VGAWaitMs|QueueRead|QueueControls|RuntimeDB|EarlyMP0|MP0Observation)$/) next
                if (!(NF==3 && $3 ~ /^ = [0-9]+$/) &&
                    !(NF==5 && $3==" = " && $5=="" && length($4)<=256 && $4 ~ /^[-a-zA-Z0-9_.+ ,=:\/]+$/)) next
            }
            if (seen[key]++) bad=1
            fields=fields "  " key $3 $4 "\n"
        }
        END {
            if (complete!=1 || bad || !nodes) exit 1
            emit()
            if (partial) print "Partial registry tree. Missing parents remain unknown."
            if (!rows) print "No matching registry records"
        }'
    ) || { echo 'Incomplete or ambiguous registry inventory' >&2; exit 1; }
    printf 'XTX inventory v2 | Darwin %s\n' "$version"
    printf 'Cached registry values. Display numbers apply only within this report.\n%s\n' "$report"
    exit 0
fi
[ "$os" = Linux ] || { echo 'Run on Linux or Anathema with ioreg' >&2; exit 1; }
printf 'XTX inventory v2 | Linux %s\n' "$version"
val() {
    if [ ! -e "$1" ]; then printf 'absent'
    elif ! cat "$1" 2>/dev/null; then printf 'unreadable'; fi
}
linkname() {
    if [ ! -L "$1" ]; then printf 'absent'
    elif target=$(readlink "$1" 2>/dev/null); then printf '%s' "${target##*/}"
    else printf 'unreadable'; fi
}
count=0
[ -d /sys/bus/pci/devices ] || { echo 'PCI inventory unavailable' >&2; exit 1; }
for d in /sys/bus/pci/devices/*; do
    case $(val "$d/class") in 0x03*) ;; *) continue;; esac
    printf '\nPCI %s driver=%s iommu_group=%s\n' "${d##*/}" "$(linkname "$d/driver")" "$(linkname "$d/iommu_group")"
    for k in vendor device revision subsystem_vendor subsystem_device boot_vga; do
        printf '%s=%s ' "$k" "$(val "$d/$k")"
    done
    echo
    if [ "$(val "$d/vendor"):$(val "$d/device")" = 0x1002:0x744c ]; then
        count=$((count+1))
        for k in mem_info_vram_total mem_info_vis_vram_total; do
            printf '%s=%s\n' "$k" "$(val "$d/$k")"
        done
        n=0
        if [ -r "$d/resource" ]; then
            while read -r start end flags; do
                case $n in 0|2|5)
                    if [ "$((start))" -ne 0 ]; then
                        printf 'BAR%s bytes=%s\n' "$n" "$((end-start+1))"
                    else printf 'BAR%s unassigned\n' "$n"; fi;;
                esac
                n=$((n+1))
                [ "$n" -lt 6 ] || break
            done < "$d/resource"
            [ "$n" -eq 6 ] || echo 'Incomplete BAR list'
        else
            echo 'BAR sizes unavailable'
        fi
        for id in 11 42 43 34 271; do
            p="$d/ip_discovery/die/0/$id/0"
            if [ ! -d "$p" ]; then
                printf 'IP %s unavailable\n' "$id"
                continue
            fi
            printf 'IP %s=%s.%s.%s harvest=%s slots=%s\n' \
                "$id" "$(val "$p/major")" "$(val "$p/minor")" "$(val "$p/revision")" \
                "$(val "$p/harvest")" "$(val "$p/num_base_addresses")"
        done
    fi
    for node in "$d"/drm/card[0-9]* "$d"/drm/renderD*; do
        [ -d "$node" ] || continue
        printf 'DRM %s\n' "${node##*/}"
        for c in "$node"/*/status; do
            [ -r "$c" ] || continue
            con=${c%/status}
            printf '  %s %s %s\n' "${con##*/}" "$(val "$c")" "$(val "$con/enabled")"
        done
    done
done
printf '\n1002:744c functions=%s (PCI ID alone does not prove XTX model)\n' "$count"
