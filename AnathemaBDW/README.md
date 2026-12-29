# AnathemaBDW

3D engine of the Intel HD Graphics 6000 (8086:1626, Broadwell GT3, MacBook Air 2017). Built from `../AnathemaHSW` with `HGT_GEN=8`; the names are its own (`names.h`, `build.sh`).

**No real chip has run this.** It runs in macOS on a simulated engine only (`../AnathemaHSW/tests/qemu`), which executes no shaders.

- Off unless the boot argument `anbdw3d=1` is there. `anbdw3dclient=1` opens it to programs of root, no more: 2 and 3 count as 1 as long as `HGT_CLEAR_PROVEN` is 0.
- One program at a time: the first to open the engine keeps it until the driver starts anew, any other is refused. The clearing of the execution units between clients exists and is checked by marks, but hasn't been seen to work on a chip.
- Not in any image, installer or kext list.
- Build: `portable/build.sh AnathemaBDW`. Host tests: `AnathemaHSW/tests/bdw.sh`, planted defects: `AnathemaHSW/tests/bdw_plant.py`.
- In macOS: `AnathemaHSW/tests/qemu/build.sh QEMU-BUILD OUT` makes a QEMU with `-device hd6000-3d`; `AnathemaHSW/tools/bdw-ask.cpp` says as root whether the engine works.
