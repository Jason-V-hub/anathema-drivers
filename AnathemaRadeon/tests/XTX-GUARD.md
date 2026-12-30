<!-- SPDX-License-Identifier: MIT -->
# Navi 31 scanout and discovery checks

Run `bash tests/run_scanout.sh` in `AnathemaRadeon`. The only planner change
rejects inconsistent graphics and SDMA versions when a caller bypasses
`identify()`. The new display guard and identity model run in host tests only.

* **Aperture.** With 24 GiB of VRAM, discovery starts at offset
  `0x5ffff0000`. The test exercises the actual P0 callback with a 10 KiB
  mock mapping. A 256 MiB BAR cannot reach it. A 32 GiB BAR covers the
  range, but its last 8 GiB are outside the modeled VRAM. Determine VRAM
  size independently and use the running OS assignment after relocation.
* **Identity.** A provider change or reset invalidates the mock sample.
  A production probe still needs a live provider locked against detach and
  reset. Require a matching boot, PCI function and reset epoch before and
  after discovery. Keep indexed writes disabled during passive discovery.
* **Display.** The synthetic DCN 3.2 and MMHUB 3.0 model separates CPU BAR
  addresses from GPU addresses. The plan reserves a prefix covering active
  surfaces, cursors and any in-window firmware framebuffer. A range match
  alone cannot identify the display owner. Verify ownership separately.
  Set `ASIC_REG` to AMD's `asic_reg` include directory to compare layouts
  against external register headers.
* **Primary surface.** The DCN 3.2 host sampler takes six additional
  words on each unblanked pipe with running timing. It refuses a pending
  flip, a nonzero primary or in-use VMID, or disagreement between the
  requested, earliest-in-use and in-use addresses. The size of an older
  picture is unknown. Even matching addresses can hide a change in size
  at the same location. VMID zero alone cannot establish direct VRAM
  addressing. These reads are non-atomic. The planner assumes a sampled
  state and does not repeat the checks on a hand-built one.
* **Training.** When long PSP memory training could overwrite the first
  32 MiB of VRAM, stop if the model reports overlap or any input is unknown.
  A normal allocator reservation cannot prevent a training write.

Before using these results in a driver, recheck the display snapshot under
a stable owner, reject unavailable reset or thermal protection, and validate
DMA mappings independently. The tests perform no device access or submission.
