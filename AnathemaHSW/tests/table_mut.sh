#!/bin/bash
# deliberate mistakes that leave an entry of the chip's tables empty: each must make table_test fail. OUT = where the programs go, JOBS = so many at once
cd "$(dirname "$0")" || exit 1; export B=${OUT:-.}/tmut; mkdir -p "$B"; export F="-std=gnu++17 -g -O2 -w"
for f in ../hgt_eu ../hgt_parse ../hgt table_test; do nice -n 19 ${CXX:-c++} $F -c $f.cpp -o "$B/$(basename $f).o" & done; wait
parts() { for p in 0 1 2 3 4 5; do timeout 60 nice -n 19 "$1" $p 2>&1 || echo "FAIL part $p (ended with $?)"; done; }
export -f parts
c++ "$B"/{hgt,hgt_eu,hgt_parse,table_test}.o -o "$B/none" && parts "$B/none" | grep -m3 'FAIL\|violation' && { echo 'it fails without a mistake, too: nothing would be shown'; exit 1; }
one() { # NUMBER|WHAT IS THERE|THE MISTAKE
	IFS="|" read -r n from to <<< "$1"; from=${from//@@/|}; to=${to//@@/|}; m="$B/m$n"      # @@ stands for |
	FROM="$from" TO="$to" python3 -I - ../hgt.cpp "$m.cpp" <<-'P' || { echo "$n THE TEXT ISN'T THERE ONCE: $from"; return; }
		import os, sys
		s = open(sys.argv[1]).read(); a = os.environ['FROM']
		sys.exit(1) if s.count(a) != 1 else open(sys.argv[2], 'w').write(s.replace(a, os.environ['TO']))
	P
	nice -n 19 ${CXX:-c++} $F -I.. -c "$m.cpp" -o "$m.o" 2> "$m.err" && ${CXX:-c++} "$m.o" "$B"/{hgt_eu,hgt_parse,table_test}.o -o "$m" || { echo "$n DOESN'T BUILD: $(head -1 "$m.err")"; return; }
	s=$(parts "$m" | grep -m1 'no entry\|video: an empty' | cut -c1-90); [ -n "$s" ] || s=$(parts "$m" | grep -m1 'FAIL\|violation' | sed 's/^/BY ANOTHER CHECK ONLY: /' | cut -c1-120)
	echo "$n ${s:+seen}${s:-NOT SEEN} :: $from -> $to" | cut -c1-260
}
export -f one
grep -v '^#' table_mut.txt | grep . | nl -w1 -s'|' | xargs -d '\n' -P "${JOBS:-8}" -I{} bash -c 'one "$1"' _ {} | sort -n
