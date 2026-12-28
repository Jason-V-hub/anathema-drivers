<!-- SPDX-License-Identifier: MIT -->
# Framebuffer diagnostics in 1.0.2

AnathemaFB declines these PCI pairs even when anfb bit 0 is set. The diagnostic
branch reads console information and PCI memory descriptors. It does not map
memory, touch GPU registers or start a device. Other drivers decide independently.

| PCI ID | Log label | Window | Diagnostic selection |
|---|---|---|---|
| 1002:744c | Navi31 | BAR0 | annavi31=1 or angpudiag=1 |
| 1002:13c0 | Radeon-13c0 | BAR0 | angpudiag=1 |
| 10de:2f04 | RTX5070 | BAR1 | angpudiag=1 |

Both flags default to off. No boot settings are changed by the tests. A PCI
ID alone does not identify every board variant. Look for the label following
"AnathemaFB: " in the kernel log. An absent message is inconclusive.

A fit means the page-rounded, pitched 32-bit image fits inside one physical
segment. It establishes neither format, tiling, ownership nor acceleration.
A virtual console address may appear outside the aperture. The aperture length
is not total VRAM. Physical addresses are omitted from diagnostic logs.

Build with the existing build.sh and macOS Kernel.framework headers.
Run the portable checks from the repository root with
`bash tests/gpu/run.sh`. The kernel path has only been simulated.
