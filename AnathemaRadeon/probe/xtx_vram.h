// SPDX-License-Identifier: MIT
#pragma once
#include "xtx_vbios.h"

// Offline geometry for one measured C8 profile. These offsets describe
// areas to preserve. They do not prove a reservation, an allocation,
// training policy, display ownership or DMA reachability. All extents
// are half open, in bytes relative to the start of VRAM.
struct xtx_vram_map {
	uint64_t low_end, reserved_start;
	uint64_t discovery_start, runtime_start;
	uint64_t p2c_start, c2p_start, training_bytes;
};

// Assume equal reported and usable sizes for this comparison only.
// Require the recorded top reservation to cover the runtime directory
// as well as discovery. This is a conservative test condition, not a
// firmware minimum. No default size if the field is absent or zero.
static inline int xtx_vram_layout(const struct xtx_vbios_info *v, uint64_t size,
                                  struct xtx_vram_map *out)
{
	const uint64_t mib = 1ULL << 20;
	const struct xtx_vram_map empty = {0, 0, 0, 0, 0, 0, 0};
	if (!out) return 0;
	*out = empty;
	if (!v || size != 24560 * mib || v->status != XTX_VBIOS_OK ||
	    v->fwinfo_frev != 3 || v->fwinfo_crev != 4 ||
	    v->fwinfo_size < XTX_VBIOS_FWINFO_OFF_FW_RESERVED + 4u ||
	    v->fw_reserved_present != 1) return 0;
	int capable = (v->firmware_capability & XTX_VBIOS_CAP_2STAGE_MEM_TRAINING) != 0;
	if (v->mem_training != (capable ? XTX_VBIOS_SET : XTX_VBIOS_CLEAR)) return 0;
	uint64_t bytes = (uint64_t)v->fw_reserved_kib << 10;
	struct xtx_vram_map m = empty;
	m.low_end = 32 * mib;
	// The linked firmware reader returns a signed 32-bit byte count.
	// Reject a value it would truncate or return with the sign bit set.
	if (bytes < mib || bytes > 0x7fffffffu || bytes > size - m.low_end) return 0;
	m.reserved_start = size - bytes;
	m.discovery_start = size - 65536;
	m.runtime_start = size - mib;
	if (capable) {
		// The P2C page falls within the 64 KiB discovery read window.
		// That window does not identify the length of the actual payload.
		m.p2c_start = size - 32768;
		m.training_bytes = 4096;
		// Round up (reserved_start - 1 MiB) without adding to a
		// possibly untrusted size. Keep a complete 4 KiB C2P page.
		m.c2p_start = (m.reserved_start - 1) & ~(mib - 1);
		if (m.c2p_start < m.low_end || m.reserved_start - m.c2p_start < m.training_bytes)
			return 0;
	}
	*out = m;
	return 1;
}
