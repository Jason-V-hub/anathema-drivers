// SPDX-License-Identifier: MIT
#pragma once
#include "xtx_cpu_pair.h"

// Include after discovery_packet_matches in discovery_host.c.
_Static_assert(XTX_SIZE == 16 * XTX_GUARD && XTX_BYTES == 14 * XTX_GUARD,
    "one guard page at each end");
static uint32_t payload_seed(unsigned engine, unsigned sequence)
{
	return sequence ^ (engine * 0x9e3779b9U);
}

// Initialize once per allocation. A rejected command must never repair a
// prior write. Use logical client order for verification, independent of GART.
void discovery_seed_pair(const struct xtx_cpu_pair *pair, unsigned engine, unsigned sequence)
{
	uint8_t src[XTX_SIZE], dst[XTX_SIZE];
	xtx_seed(src, dst, payload_seed(engine, sequence));
	for (unsigned s = 0; s < 32; ++s)
		memcpy(pair->page[s], (s < 16 ? src : dst) + (s % 16) * XTX_GUARD, XTX_GUARD);
}

int discovery_check_pair(const struct xtx_cpu_pair *pair, unsigned engine, unsigned sequence, int copied)
{
	uint8_t src[XTX_SIZE], dst[XTX_SIZE];
	for (unsigned s = 0; s < 32; ++s)
		memcpy((s < 16 ? src : dst) + (s % 16) * XTX_GUARD, pair->page[s], XTX_GUARD);
	return xtx_check(src, dst, payload_seed(engine, sequence), copied);
}

int discovery_payload_trial(const uint32_t *cmd, const uint64_t *ptes,
    uint64_t aperture, unsigned engine, unsigned sequence, unsigned *copied,
    const struct xtx_cpu_pair *pair)
{
	if (!cmd || !ptes || !copied || *copied || !pair || engine > 1 || (aperture & 0x3fffff) ||
	    !aperture || aperture > UINT64_MAX-0x3fffff) return -1;
	const uint64_t source = (uint64_t)cmd[3] | ((uint64_t)cmd[4] << 32);
	const uint64_t target = (uint64_t)cmd[5] | ((uint64_t)cmd[6] << 32);
	if (source != aperture + 0x41000 + engine*0x40000 ||
	    target != source + XTX_SIZE || !discovery_packet_matches(cmd, source, target)) return -1;
	ptes += (source - aperture) / XTX_GUARD - 1;
	uint8_t *map[32] = {0};
	for (unsigned s = 0; s < 32; ++s) {
		if (s % 16 == 0 || s % 16 == 15) {
			if (ptes[s]) return -1;
			continue;
		}
		if ((ptes[s] & 4095) != (s < 16 ? 0x27 : 0x67)) return -1;
		const uint64_t token = ptes[s] & ~4095ULL;
		unsigned found = 0;
		while (found < 32 && pair->dma[found] != token) ++found;
		if (!token || found != s) return -1;
		map[s] = pair->page[found];
	}
	// Even a bad last translation must leave the entire pair pristine.
	if (discovery_check_pair(pair, engine, sequence, 0)) return -1;
	for (unsigned page = 1; page < 15; ++page) {
		memcpy(map[16+page], map[page], XTX_GUARD);
		++*copied;
	}
	return discovery_check_pair(pair, engine, sequence, 1) ? -1 : 0;
}
