#!/bin/bash
# 802.11v, asked to move: anx_btm.h. test_btm.sh FOLDER, or test_btm.sh FOLDER mutants: with each part taken out, which it must notice.
# SPDX-License-Identifier: BSD-3-Clause
set -e; cd "$(dirname "$0")"; t=$1; H=../include/anx_btm.h
build() { mkdir -p "$t/i"; cp "$1" "$t/i/anx_btm.h"; nice -n 39 ${CXX:-clang++} -std=gnu++17 -Wall -Werror -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -I"$t/i" test_btm.cpp -o "$t/test_btm"; }
build $H; "$t/test_btm"; [ "$2" = mutants ] || exit 0
n=0 bad=0
while IFS='|' read -r what edit; do
	n=$((n + 1)); perl -0pe "$edit" $H > "$t/mut"; cmp -s $H "$t/mut" && { echo "changes nothing: $what"; bad=1; continue; }
	build "$t/mut" > "$t/out" 2>&1 || { echo "does not build: $what"; bad=1; continue; }
	if timeout 120 "$t/test_btm" > "$t/out" 2>&1; then echo "NOT caught: $what"; bad=1; else echo "caught: $what"; fi
done <<'M'
a group is answered|s/ \|\| !alone//
another action counts|s/ \|\| body\[1\] != kRequest//
no pause between looks|s/looked && now - lookedMs < kLookMs/false/
no pause after a move|s/moved && now - movedMs < kMoveMs/false/
a second one in a look is not answered|s/if \(body\[2\] == token\)/if (true)/
a second one ends the look|s/\t\t\twaiting = true;\n\t\t\treturn kRefuse/\t\t\treturn kRefuse/
the look answers the second one|s/token = first;/(void)first;/
preference 0 counts|s/!c.preference \|\| //
our own access point counts|s/ \|\| !memcmp\(c.bssid, own, 6\)//
6 GHz counts|s/\(e\[10\] >= 131 && e\[10\] <= 137\) \|\| //
a group address counts|s/ \|\| \(c.bssid\[0\] & 1\)//
channel 0 counts|s/ \|\| !c.channel//
the list runs over|s/ && n < kMost//
a short entry is read|s/l >= 13 && //
a cut entry is read|s/if \(len - 2 < l\)\n\t\t\t\treturn false;//
the web address is not skipped|s/if \(mode & kUrl\)/if (false)/
the web address is not checked|s/ \|\| len - 1 < p\[0\]//
the end of the network is not skipped|s/if \(mode & kTermination\)/if (false)/
the end of the network is not checked|s/if \(len < 12\)\n\t\t\t\treturn false;//
a subelement runs over|s/ && o \+ 2 \+ e\[o \+ 1\] <= l//
the list bit is not looked at|s/if \(!\(mode & kList\)\)\n\t\t\treturn false;//
no target in the answer|s/\t\tmemcpy\(reply \+ 5, bssid, 6\);\n//
M
[ $bad = 0 ] && echo "btm: $n of $n mutants caught"; exit $bad
