<!-- SPDX-License-Identifier: MIT -->
# Navi 31 revision C8 firmware model

Run from `AnathemaRadeon` on a host with the Clang sanitizer runtimes.

```sh
CC=clang CXX=clang++ bash probe/host-tests/run_xtx_fw_intake.sh
CC=clang bash tests/run_xtx_fw_files.sh
```

The intake test uses a digest callback double. The file-provider test
uses the existing host SHA-256 implementation and synthetic files in a
temporary directory. It covers missing or changed files, partial reads,
link and ownership checks, bounded waits, concurrent lookups and teardown.
A lookup holds its bytes until the caller releases them exactly once.
The model rejects saturated borrow counts. A release at zero prevents
future lookups and unloads. Readiness and the number of active references
share one atomic state. An unload that finds a reference leaves that state
unchanged, and a lookup outside the manifest never takes a reference.
The counter cannot distinguish a duplicate release from another user's
release while other references are outstanding.

The reference profile for PCI `1002:744c` revision C8 assumes PSP loading,
GC 11.0.0, MES scheduler 2 and SDMA 6.0.0. Eleven names, sizes and hashes
in `probe/xtx_c8_pins.h` describe the selected PSP, SMU, graphics, MES
and SDMA images from linux-firmware revision
`6569e83cfaab540272bc7ae4a28957a00e9f8d1a`. No payloads are included.
The model requires the complete set and validates the two adjacent SDMA
thread images. It rejects an unlisted fallback scheduler.

No kernel provider is connected. Before integrating one, verify the
profile against live discovery, review the manifest independently and
enforce path ownership and link checks on every open. Keep downloads and
firmware embedding out of the driver build. A verified set alone cannot
authorize a GPU reset, firmware upload or SDMA submission.
