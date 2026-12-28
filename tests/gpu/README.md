<!-- SPDX-License-Identifier: MIT -->
# Offline GPU tests

Run `bash tests/gpu/run.sh` with a C++17 compiler and a C compiler.
The tests use synthetic console addresses and a simulated Blackwell identifier.
They do not access a GPU or establish display, compute or Metal support.

The SDMA prototype encodes linear copies for an explicitly selected packet
format. Its host interpreter checks visible pixels and untouched row padding.
There is no automatic engine selection, firmware, memory manager, hardware
queue or submission path. Never use PCI aperture addresses as GPU virtual
addresses. A real backend must validate mappings, permissions, aliases,
residency and synchronization before using a command buffer.

The packet layout was independently implemented from AMD's MIT-licensed
files at Linux v6.12. No kernel implementation or headers are included.

- [SDMA 5.2 commands](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/sdma_v5_2.c#L1756-L1771) and [packet fields](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/navi10_sdma_pkt_open.h)
- [SDMA 6.0 commands](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/sdma_v6_0.c#L1580-L1595) and [packet fields](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/amd/amdgpu/sdma_v6_0_0_pkt_open.h)
