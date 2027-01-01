// SPDX-License-Identifier: MIT
// Test data only. Requires probe/host-tests/discovery_fixture.h.
// Scalar observations from the C8 board. Other fields are zero or invented.
// These dword indices are not an address list for accessing a device.
#pragma once
#include <assert.h>

static void xtx_c8_segments(size_t gc, size_t s0, size_t s1, size_t hub)
{
	const uint32_t starts[] = {0x1260,0xa000,0x1c000,0x2402c00};
	const size_t blocks[] = {gc,s0,s1};
	const unsigned ids[] = {11,42,43};
	for (unsigned i=0; i<3; ++i) {
		const size_t pos = blocks[i];
		assert(pos >= 8 && pos <= sizeof(bin)-16 && bin[pos-8] == ids[i] &&
		       !bin[pos-7] && !bin[pos-6] && bin[pos-5] == 4);
		for (unsigned k=0; k<4; ++k) w32(pos+4*k,starts[k]);
	}
	assert(hub >= 8 && hub <= sizeof(bin)-8 && bin[hub-8] == 34 &&
	       !bin[hub-7] && !bin[hub-6] && bin[hub-5] == 2);
	w32(hub,0x1a000);
	w32(hub+4,0x2408800);
}

static void xtx_c8_dcn_segments(size_t pos)
{
	const uint32_t bases[] = {0x12,0xc0,0x34c0,0x9000,0x2403c00};
	assert(pos >= 8 && pos <= sizeof(bin)-sizeof(bases) && (bin[pos-8] | bin[pos-7]<<8) == 271 &&
	       !bin[pos-6] && bin[pos-5] == 5);
	for (unsigned i=0; i<5; ++i) w32(pos+4*i,bases[i]);
}

/* Return only the two indices for the display model. Require the same
 * GC and SDMA segments that the rest of the fixture uses. The caller
 * checks the trailing slots which the P0 parser does not retain. */
struct xtx_c8_display_map {
	uint32_t dcn, hub;
};

static int xtx_c8_model_layout(const struct rp_result *r, struct xtx_c8_display_map *out)
{
	if (!out) return 0;
	out->dcn = out->hub = 0;
	if (!r || r->num_dies != 1 || r->ip_version != 3 || r->count < 5 ||
	    r->count >= RP_MAX_BLOCKS || r->has_harvest_table != 1) return 0;
	const struct {
		unsigned id, major, minor, slots;
		uint32_t base0, base1, base2;
	} expected[] = {
		{11, 11,0,4, 0x1260,0xa000,0x1c000},
		{42,  6,0,4, 0x1260,0xa000,0x1c000},
		{43,  6,0,4, 0x1260,0xa000,0x1c000},
		{34,  3,0,2, 0x1a000,0x2408800,0},
		{271, 3,2,5, 0x12,0xc0,0x34c0}
	};
	struct xtx_c8_display_map map = {0,0};
	for (unsigned j=0; j<sizeof(expected)/sizeof(expected[0]); ++j) {
		const struct rp_block *found = NULL;
		for (int i=0; i<r->count; ++i) {
			const struct rp_block *b = &r->block[i];
			if (b->hw_id != expected[j].id) continue;
			if (found || b->instance || b->die || b->harvest || b->revision ||
			    b->variant || b->subrev || b->major != expected[j].major ||
			    b->minor != expected[j].minor || b->num_base != expected[j].slots ||
			    b->base0 != expected[j].base0 || b->base1 != expected[j].base1 ||
			    b->base2 != expected[j].base2) return 0;
			found = b;
		}
		if (!found) return 0;
		if (found->hw_id == 34) map.hub = found->base0;
		if (found->hw_id == 271) map.dcn = found->base2;
	}
	*out = map;
	return 1;
}

static size_t xtx_c8_gc_table(size_t g)
{
	const unsigned bytes = 132;
	assert(g <= sizeof(bin)-bytes && !bin[20] && !bin[21]);
	memset(bin+g,0,bytes);
	w32(g,0x4347); w16(g+4,1); w16(g+6,2); w32(g+8,bytes);
	w32(g+12,6); w32(g+16,4); w32(g+20,0); w32(g+24,4);
	w32(g+28,24); w32(g+56,32);
	w32(g+72,1); w32(g+76,2); w32(g+80,4); w32(g+84,4);
	w32(g+88,8); w32(g+92,24); w32(g+96,96); w32(g+100,2);
	w32(g+108,1); w32(g+120,4); w32(g+128,6144);
	w16(20,g); w16(22,sum(g,bytes)); w16(24,bytes);
	return g+bytes;
}
