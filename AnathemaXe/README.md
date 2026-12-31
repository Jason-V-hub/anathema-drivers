# AnathemaXe: Intel Xe-LP graphics (experimental)

**Experimental.** Nothing happens without the boot argument `anametal`, and it matches two chips only: `8086:a7ad`
(Raptor Lake, Intel Core 3 100U) and `8086:a7a8` (Core i5-13420H; there only the start tests have run, see below). The rest of this
paragraph is about a7ad. An earlier version of this code ran on one laptop with that chip, an HP 14 inch: the
macOS 27.3 desktop drawn by the GPU, through AnathemaMetal and Mesa's ANV. The version here is that code moved to the
current AnathemaAccel and AnathemaFB, with stricter checks in the user client. **This version ran there too** (December 28, 2026,
a first short run of a few minutes): the desktop and Discord on the GPU at the same time, no hang.

Two later fixes come from the laptop's own build, where they ran: programs take turns on an engine (before, a second
program's job could push the first one's off the engine, and that never ended), and the window server need not wait for the
GPU for each frame (dragging a window there went from 23-30 to 56-59 frames a second at 60 Hz).

AnathemaXe is the kernel half: address spaces, buffers, the render and the copy engine, sync objects, behind the
AnathemaGPU interface (`NVClean/src/uapi/AnathemaGPU.h`). The other parts:

- `AnathemaFB` (`hw_gen12.cpp`): the running display pipe, page flips and the panel's backlight on Gen12
- `AnathemaAccel`: the accelerator and display pipes for this chip
- Vulkan: Mesa's ANV with a backend for this driver, `tools/m27/virtio3d/mesa/anv` in the main repository
- Metal: AnathemaMetal on that Vulkan driver

## Turning it on

`anfb=7 anametal=1 anaiop=1`, with AnathemaXe.kext in the kernel collection and the Vulkan driver and AnathemaMetal
installed. Off again: remove `anametal`.

| boot argument | |
|---|---|
| `anxefb=1` | a7a8 only: AnathemaFB takes the screen there too. Without it the screen stays as the firmware set it and the processor draws the desktop. Never tried on that chip |
| `anxerender=0` | no render engine for programs, copies only |
| `anxebusy=0` | the window server's Metal waits for the GPU before it hands a frame over (live: `sysctl debug.anathema_xebusy`) |
| `anxenap=1000` | waiting callers look at the GPU every 1 ms instead of every 0.2 ms (live: `sysctl debug.anathema_xenap`) |
| `anmocs=0` | leaves the GPU's cache settings as the firmware had them |
| `anxefreq=0` | does not ask for the top clock |
| `anflip=0` | copies each frame to the screen instead of flipping to it (AnathemaFB) |
| `anxeself=1`, `2`, `4` (add them up) | tests at start: copy engine, user client, render engine. Results are properties of the GPU's PCI device: `ioreg -l \| grep anathema-xe` |

What it measures while running is in `ioreg -l | grep AnathemaXe` (clock, job times, refused calls).

## Known limits

- one machine tested in full (a7ad). On a7a8 the start tests passed on one laptop (`anxeself=7`: copy engine 200 of 200, render engine 200 of 200,
  user client 60 jobs); no Vulkan, Metal or display part has run there. The list is `shared/xe_chips.h`; other Xe-LP chips are left out
  on purpose until somebody runs them
- no interrupts: finished jobs are found by polling. The next job waits until the GPU says that it has saved the last one's context
  (`AnathemaXeSaves` in `ioreg` counts that), or for 0.4 ms after the job's end if it does not say so. Only the simulated chip has shown this
  so far: whether the real one writes that sign, and how long a save takes there, is not measured yet
- one job in flight per channel and per engine; no compute or video engine; no sleep and wake
- the GPU is asked for its top clock all the time, which costs battery
- a job that never ends holds the driver for 2 seconds before the engine is reset. If the engine does not come back from that, no more
  jobs run until the next start, and what the job could reach stays allocated
- no video decoding, no external displays

## Test without the hardware

`test/run.sh` runs the driver's own source, core and user client, on a made-up IOKit and a simulated chip.

## Origin

Our own code, MIT. `xe_lrc_tables.inc` and the cache tables in `AnathemaXe.cpp` are data from the Linux xe driver (MIT,
Copyright Intel Corporation). The hardware facts are from Intel's public documentation and that driver.
