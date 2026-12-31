# AnathemaBDW

3D engine of the Intel HD Graphics 6000 (8086:1626, Broadwell GT3, MacBook Air 2017). Built from `../AnathemaHSW` with `HGT_GEN=8`; the names are its own (`names.h`, `build.sh`).

On a real chip (MacBookAir7,2, 2026-12-30) so far: the driver's own start (all 7 stages), its two built-in clients in turn (copy commands, no shaders) and the clearing of the execution units. **No program has drawn or computed on a real one yet.** The simulated engine (`../AnathemaHSW/tests/qemu`) executes no shaders.

- Off unless the boot argument `anbdw3d=1` is there. `anbdw3dclient=1` opens it to programs of root, 2 also to WindowServer, 3 to every program of the user logged in at the machine. `anbdw3ddesk=2` with 3: programs may use it, the desktop stays drawn by the processor.
- Several programs in turn: between two the execution units' registers and local memory are cleared (`HGT_CLEAR_PROVEN` 1). Seen on the real chip with the test build: without the clearing the second client found 42000 registers in 336 threads and 98304 dwords of the first, with it none.
- Not in any image, installer or kext list.
- Build: `portable/build.sh AnathemaBDW`. Host tests: `AnathemaHSW/tests/bdw.sh`, planted defects: `AnathemaHSW/tests/bdw_plant.py`.
- In macOS: `AnathemaHSW/tests/qemu/build.sh QEMU-BUILD OUT` makes a QEMU with `-device hd6000-3d`; `AnathemaHSW/tools/bdw-ask.cpp` says as root whether the engine works.
