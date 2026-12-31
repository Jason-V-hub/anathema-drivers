#!/bin/bash
# air.sh DIR   air.py with rootcanal, no network but its own, nothing of the home folder visible but the bench
# rootcanal, py and site lie beside it, or in the folder BENCH names
M=$(dirname "$(readlink -f "$0")"); B=${BENCH:-$M}; mkdir -p "$1"; D=$(readlink -f "$1")
exec bwrap --ro-bind /usr /usr --symlink usr/lib /lib --symlink usr/lib64 /lib64 --symlink usr/bin /bin --ro-bind /etc /etc --proc /proc --dev /dev --tmpfs /tmp --unshare-all --die-with-parent \
  --ro-bind "$B" "$B" --ro-bind "$M" "$M" --bind "$D" "$D" --setenv ROOTCANAL "$B/rootcanal" --setenv HOME /tmp --setenv PYTHONPATH "$B/site" --setenv PEERS "${PEERS:-lekbd lemouse kbd phones}" --chdir /tmp "$B/py/bin/python3.13" -s "$M/air.py" "$D"
