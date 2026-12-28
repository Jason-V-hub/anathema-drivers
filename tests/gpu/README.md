<!-- SPDX-License-Identifier: MIT -->
# Offline GPU tests

Run `bash tests/gpu/run.sh` with a C++17 compiler and a C compiler.
The tests use synthetic console addresses and a simulated Blackwell identifier.
They do not access a GPU or establish display, compute or Metal support.

The SDMA prototype encodes linear copies for an explicitly selected packet
format. Its host interpreter checks visible pixels and untouched row padding.
There is no live discovery, firmware, memory manager, hardware
queue or submission path. Never use PCI aperture addresses as GPU virtual
addresses. A real backend must validate mappings, permissions, aliases,
residency and synchronization before using a command buffer.

The packet layout was independently implemented from AMD's MIT-licensed
files at Linux v6.12. No kernel implementation or headers are included.

- [SDMA 5.2 commands](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/sdma_v5_2.c#L1756-L1771) and [packet fields](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/navi10_sdma_pkt_open.h)
- [SDMA 6.0 commands](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/sdma_v6_0.c#L1580-L1595) and [packet fields](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/sdma_v6_0_0_pkt_open.h)

## Discovery and device identity

The AMD parser reads an in-memory discovery binary supplied by the caller.
It interprets primary graphics and SDMA0 records in v3 and v4 tables with
ordered dies. It never reads device memory. Unsupported versions or malformed
records leave the engine unknown. An engine selection identifies only a
packet layout. It does not indicate that engines are enabled or that firmware,
queues, address spaces or fences are ready. The fixtures are synthetic.

Format references from AMD's MIT-licensed Linux v6.12 files include the
[discovery layout](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/include/discovery.h),
[hardware IDs](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/include/soc15_hw_ip.h)
and [checksum coverage](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/amdgpu_discovery.c#L426-L450).
No upstream source is bundled.

The Linux NVClean build also runs its existing user-client checks with
`FAMILY=gb205`. This reuses the Blackwell engine model and supplies synthetic
RTX 5070 PCI and chipset values. It checks both device info and the chipset
query. A matching identity cannot establish that the physical card works.
The driver still requires its own boot display for the framebuffer path.

## Scanout layout checks

The offline AMD adapter consumes the same AnaScanoutFrame declaration used by
AnathemaFB and AnathemaAccel. It accepts only exact-size linear, uncompressed
BGRA or BGRX copies with matching destination format. It takes separate GPU
mappings and deliberately ignores the physical address field. The caller must
establish GPU mappings and keep them resident. No display callback is installed.

The x86_64 host test also exercises NVClean's actual fallback copy function
with simulated memory descriptors. It checks the visible surface, the borders
of partial frames, untouched pitch padding and the hidden surface after flips.

## AMD mappings and DisplayPort docks

The reusable AMD headers live in AnathemaFB/amd. planMapped splits a linear
copy across GPU virtual ranges in descriptor order, skipping pitch padding.
It checks the active VM generation, adapter, residency, access, backing IDs,
address limits and output capacity. It relies on a trusted mapping owner to
supply canonical IDs, pin the pages, and synchronize with the display engine.
The fixtures exercise both packet formats without inferring IP from PCI IDs.

AnathemaFB/mst_link.h reads DisplayPort receiver capabilities, configuration
and lane status through a caller-supplied AUX reader. The synthetic MST dock
tests cover two and four lanes, short reads and failed training. Enabled means
the MST control bit is set on a trained link. Downstream enumeration, stream
allocation and physical display output remain untested. There is no live AUX
backend. A USB hub appearing on the host cannot confirm a DisplayPort route.

See [AMD DisplayPort transmitter MST sequence](https://docs.amd.com/r/en-US/pg299-v-dp-txss1/Enabling-MST).
All new code is original MIT source. No third-party headers are bundled.
