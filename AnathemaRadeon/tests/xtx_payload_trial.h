// SPDX-License-Identifier: MIT
#pragma once

// Include after discovery_packet_matches in discovery_host.c.
int discovery_payload_trial(const uint32_t *cmd, const uint64_t *ptes,
    uint64_t aperture, unsigned engine, unsigned sequence, unsigned *copied)
{
	_Static_assert(XTX_SIZE == 16 * XTX_GUARD && XTX_BYTES == 14 * XTX_GUARD,
	    "one guard page at each end");
	if (!cmd || !ptes || !copied || engine > 1 || (aperture & 0x3fffff) ||
	    !aperture || aperture > UINT64_MAX-0x3fffff) return -1;
	// Independently decode both 64-bit packet addresses. Never use them
	// as host pointers. Require this engine's aligned guarded pair.
	const uint64_t source = (uint64_t)cmd[3] | ((uint64_t)cmd[4] << 32);
	const uint64_t target = (uint64_t)cmd[5] | ((uint64_t)cmd[6] << 32);
	if (source != aperture + 0x41000 + engine*0x40000 ||
	    target != source + XTX_SIZE || !discovery_packet_matches(cmd, source, target)) return -1;
	ptes += (source - aperture) / XTX_GUARD - 1;
	const uint64_t base = 0x5100000000ULL + engine * 0x20000000ULL;
	// Scatter the source and destination into independent backing pages.
	// The producer and verifier use slot order, the copy uses translations.
	static uint8_t frames[32][XTX_GUARD];
	uint8_t src[XTX_SIZE], dst[XTX_SIZE], *map[32] = {0};
	const uint32_t seed = sequence ^ (engine * 0x9e3779b9U);
	xtx_seed(src, dst, seed);
	for (unsigned s = 0; s < 32; ++s) {
		const unsigned offset = (s % 16) * XTX_GUARD;
		memcpy(frames[(s*13)%32], (s < 16 ? src : dst) + offset, XTX_GUARD);
	}

	for (unsigned s = 0; s < 32; ++s) {
		if (s % 16 == 0 || s % 16 == 15) {
			if (ptes[s]) return -1;
			continue;
		}
		const uint64_t phys = ptes[s] & ~4095ULL;
		if ((ptes[s] & 4095) != (s < 16 ? 0x27 : 0x67) || phys < base ||
		    (phys-base) % 0x11000 || (phys-base) / 0x11000 != s) return -1;
		const unsigned frame = (unsigned)((phys-base) / 0x11000);
		map[s] = frames[(frame*13)%32];
	}
	// Reject any invalid final translation before touching the first byte.
	for (unsigned page = 1; page < 15; ++page) {
		memcpy(map[16+page], map[page], XTX_GUARD);
		++*copied;
	}
	for (unsigned s = 0; s < 32; ++s) {
		const unsigned offset = (s % 16) * XTX_GUARD;
		memcpy((s < 16 ? src : dst) + offset, frames[(s*13)%32], XTX_GUARD);
	}
	return xtx_verify(src, dst, seed) ? -1 : 0;
}
