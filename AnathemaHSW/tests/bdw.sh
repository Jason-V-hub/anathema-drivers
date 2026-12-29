#!/bin/bash
# host tests of the Gen8 engine on the simulated Broadwell; OUT = where the program goes
set -e
cd "$(dirname "$0")"; B=${OUT:-.}
F="-std=gnu++17 -g -O1 -Wall -Wno-unused-parameter -DHGT_GEN=8 -fsanitize=address,undefined -fno-sanitize-recover=undefined"
nice -n 39 ${CXX:-c++} $F ${X:-} bdw_test.cpp ${ENGINE:-../hgt.cpp} -I.. -o "$B/bdw_test"
nice -n 39 ${CXX:-c++} $F -DREAL_CHECKER -Wno-unused-function -Wno-unused-variable bdw_test.cpp ../hgt.cpp ../hgt_parse.cpp -I.. -o "$B/bdw_real"
"$B/bdw_real"
(ulimit -t 600; "$B/bdw_test" "$@")
