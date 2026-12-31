# AnathemaBDW

3D engine of the Intel HD Graphics 6000 (8086:1626, Broadwell GT3, MacBook Air 7,2 and a few small PCs). Built from `../AnathemaHSW` with `HGT_GEN=8`; the names are its own (`names.h`, `build.sh`). The display is AnathemaFB's (`idisp_panel.cpp`, `idisp_hsw.cpp`), the Vulkan driver is Mesa's hasvk (`tools/m27/hasvk`).

On by itself on 8086:1626, as AnathemaHSW is on the HD 4600; no other Broadwell chip is matched.

Seen on a real chip (one MacBook Air 7,2, 2026-12-30 and 31): all 7 stages of the start; the clearing of the execution units between two programs (without it the second one found 42000 registers and 98304 dwords of the first, with it none); 327 of 327 of our drawing and compute tests; 2204 cases of Vulkan's CTS, 1571 passed, 633 not offered, none failed; the desktop drawn on the chip, with those tests beside it.
On the simulated chip only (`../AnathemaHSW/tests/qemu`): the engine's rest with nothing to do (a real HD 4600 does it), sleep and wake, the panel off and on, a second monitor, unloading, every fault. **No PC with this chip has run it, and no Mac for longer than some hours.**

- `anbdw3d=0`: everything off, the display is left as the firmware made it. `anfb=0` leaves only the display alone. `anbdw3ddesk=2`: programs may use the chip, the desktop is drawn by the processor.
- `anbdw3dclient=1` allows programs of root only, 2 also WindowServer, 3 (what it is without the argument) every program of the user logged in at the machine.
- AnathemaFB keeps the panel lit and doesn't offer sleep, as in every start of the real Mac. `anfbbdw=1` switches the panel off and lets the Mac sleep, `anfbbdw=0` leaves the display to macOS's own driver.
- `anbdw3dpark=0`: the engine never rests. `anbdw3dstage=1` to `7`: a first start in steps, each with a pause (`AnathemaHSW.cpp`).
- Build: `portable/build.sh AnathemaBDW`. Host tests: `AnathemaHSW/tests/bdw.sh`, planted defects: `AnathemaHSW/tests/bdw_plant.py`.
- In macOS: `AnathemaHSW/tests/qemu/build.sh QEMU-BUILD OUT` makes a QEMU with `-device hd6000-3d`; `AnathemaHSW/tools/bdw-ask.cpp` says as root whether the engine works.
