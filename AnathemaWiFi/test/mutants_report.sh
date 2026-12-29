#!/bin/bash
# mutants_report.sh DEF DIR OBJECT...: each check of what the card says of a received frame, left out once in one maker's driver (DEF,
# DIR as for test_keynum.cpp); test/host/test_report must notice every time, and not without a change
cd "$(dirname "$0")/.." || exit 1
. test/judge.sh
def=$1 dir=$2; shift 2
d=$(mktemp -d); trap 'rm -rf "$d"' EXIT; t=$d/AnathemaWiFi
mkdir -p "$t/test"; cp -r include src "$t/"; cp -r test/host "$t/test/"; cp -r ../shared "$d/"
sh "$t/test/host/forward.sh" "$d/inc"; F=$(ls src/$dir/*Backend.cpp); bad=0; n=0; O=("$@")
try() {         # WHAT, OLD, NEW ("same": no change)
	F=$F OLD=$2 NEW=$3 python3 - "$t/$F" <<'PY' || { echo "mutants_report: not there once: $1"; bad=1; return; }
import os, sys
s, o = open(os.environ['F']).read(), os.environ['OLD']
if s.count(o) != 1: sys.exit(1)
open(sys.argv[1], 'w').write(s.replace(o, os.environ['NEW']))
PY
	n=$((n + 1))
	clang++ -std=gnu++17 -O1 -w -fsanitize=address,undefined -fno-access-control -D$def -I"$d/inc" -I"$t/src/crypto" -I"$t/src/iwl" -I"$t/src/$dir" "$t/test/host/test_report.cpp" "${O[@]}" -o "$t/m" || { echo "does not compile: $1"; bad=1; return; }
	if [ "$1" != same ]; then ASAN_OPTIONS=detect_leaks=0 judge "$1, $def" "$t/out" 100 "$t/m" || bad=1
	else ASAN_OPTIONS=detect_leaks=0 timeout 1500 "$t/m" > "$t/out" 2>&1 || { echo "$def: fails without a change"; tail -3 "$t/out"; bad=1; }; fi
}
if [ $def = MEDIATEK ]; then
	try same 'sec == MT_CIPHER_AES_CCMP' 'sec == MT_CIPHER_AES_CCMP'
	try 'any cipher' 'sec == MT_CIPHER_AES_CCMP' 'sec != 0'
	try 'no key for it' ' && !(d1 & (MT_RXD1_NORMAL_CLM | MT_RXD1_NORMAL_CM));' ';'
	for e in FCS_ERR TKIP_MIC_ERR ICV_ERR; do try "$e" "MT_RXD1_NORMAL_$e |" '0 |'; done
	try 'an Ethernet frame that was not opened' '(fc4 & 0x4000) || ' ''
	try 'an Ethernet frame, key mismatch' ' || (d1 & MT_RXD1_NORMAL_CM)' ''
fi
if [ $def = INTEL ]; then
	try same '!= IWL_RX_MPDU_STATUS_SEC_CCM)' '!= IWL_RX_MPDU_STATUS_SEC_CCM)'
	try 'any cipher' '!= IWL_RX_MPDU_STATUS_SEC_CCM)' '== 0x900)'
	try 'only none refused' '!= IWL_RX_MPDU_STATUS_SEC_CCM)' '== 0)'
	try 'only 7 refused' '!= IWL_RX_MPDU_STATUS_SEC_CCM)' '== IWL_RX_MPDU_STATUS_SEC_MASK)'
	try 'neither bit taken away' 'status &= ~(uint32_t)(IWL_RX_MPDU_STATUS_DECRYPTED | IWL_RX_MPDU_STATUS_MIC_OK);' 'status &= ~0u;'
fi
echo "mutants_report, $def: $n tried"
exit $bad
