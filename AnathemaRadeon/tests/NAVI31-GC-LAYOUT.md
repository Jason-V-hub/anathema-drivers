<!-- SPDX-License-Identifier: MIT -->
# C8 discovery layout

Run `bash tests/run_xtx_gc_layout.sh` from AnathemaRadeon.
Set `CC=clang CXX=clang++ SANITIZE=1` to add AddressSanitizer and
UndefinedBehaviorSanitizer. The test needs no GPU, ROM, firmware or SDK.

## Observations on one RX 7900 XTX

Two groups of three reads of the existing discovery window agreed.
The table reported one die, IP discovery v3 and 61 records. GC v1.2
occupied 132 bytes. Its six shader engines, two arrays per engine and
four workgroup processors per array imply 96 compute units at two CUs
per workgroup processor. Four render backends per engine imply 24.
These limits do not establish which units are active.

| Block | Version | Segment bases in dwords |
| --- | --- | --- |
| GC | 11.0.0 | 0x1260, 0xa000, 0x1c000, 0x2402c00 |
| SDMA0 and SDMA1 | 6.0.0 | Same as GC |
| MMHUB | 3.0.0 | 0x1a000, 0x2408800 |

The last segment in each row is outside the direct 1 MiB register
aperture. Range checks take dwords and reject an addition that would
cross the end of the window. No segment is used to access hardware.

## What the test verifies

The fixture builds four records and a separate, empty harvest table.
It uses only selected scalar values. The remaining fields are synthetic.
It verifies P0's parsed versions, base slots and harvest flags. Since
`rp_block` exposes only the first three bases and GC metadata is optional,
a separate test comparison checks the fixed fourth slot and locates the
GC payload through its directory entry. C assertions pin offsets against
the project's AMD discovery header.

The test flips each bit of the 16-bit outer checksum with every inner
record intact. It also changes one padding byte before the relocated GC
table. Correcting just the outer checksum must restore a successful parse.

The F32 observation uses two distinct replies in RAM. The short aperture
case must return no sample and make no reads. This is a host test. It
cannot establish power state, ring readiness, or permission to submit work.
