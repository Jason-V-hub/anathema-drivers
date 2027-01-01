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
