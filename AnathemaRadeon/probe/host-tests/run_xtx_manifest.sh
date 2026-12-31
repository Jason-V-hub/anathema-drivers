#!/bin/bash
# SPDX-License-Identifier: MIT
# Validate flag propagation and matching in a disposable mock build.
# No compiler, linker or kernel headers required.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
mkdir "$tmp/probe"
cp build.sh Info.plist "$tmp/probe/"
cat > "$tmp/clang" <<'STUB'
#!/bin/bash
printf '%s\n' "$*" >> "$TRACE"
STUB
chmod +x "$tmp/clang"
cp "$tmp/clang" "$tmp/clang++"
export TRACE="$tmp/flags" KEXTLD=$(type -P true) XNU="$tmp" IOKIT_HEADERS="$tmp" PATH="$tmp:$PATH"
unset RADEON_P0_XTX_ONLY RADEON_P0_APERTURE_ONLY
bash "$tmp/probe/build.sh" > /dev/null
cmp "$tmp/probe/build/AnathemaRadeonP0.kext/Contents/Info.plist" Info.plist
if grep -q 'DRADEON_P0_' "$TRACE"; then exit 1; fi
: > "$TRACE"
export RADEON_P0_XTX_ONLY=1
bash "$tmp/probe/build.sh" > /dev/null
plist="$tmp/probe/build-xtx/AnathemaRadeonP0.kext/Contents/Info.plist"
grep -Fq '<string>0x744c1002</string>' "$plist"
grep -Fq '<key>com.apple.iokit.IOPCIFamily</key>' "$plist"
if grep -Fq 0x00001002 "$plist"; then exit 1; fi
[[ $(grep -c 'DRADEON_P0_APERTURE_ONLY=1.*DRADEON_P0_XTX_ONLY=1' "$TRACE") == 3 ]]
if RADEON_P0_APERTURE_ONLY=0 bash "$tmp/probe/build.sh" 2>/dev/null; then exit 1; fi
if RADEON_P0_XTX_ONLY=2 bash "$tmp/probe/build.sh" 2>/dev/null; then exit 1; fi
echo 'XTX P0 mock manifest, compile flags and conflicts passed'
