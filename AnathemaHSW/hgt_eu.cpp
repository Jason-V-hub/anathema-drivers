// SPDX-License-Identifier: MIT
// See hgt_eu.h. One compute job: two groups (Gen8: six) that own a half slice's shared local memory each, and one for each thread that is left, all of one hardware
// thread. None ends before the last one runs, so each has a hardware thread to itself (shaders/clear.asm), and each leaves a mark
// that says which one it had. That a driver has to clear the registers at all is known from Linux's i915 (gt/gen7_renderclear.c,
// MIT, Copyright (c) 2019 Intel Corporation), whose job waits a fixed time instead. The order of the commands follows Mesa's
// hasvk (src/intel/vulkan_hasvk, MIT, Copyright (c) 2015 Intel Corporation).
#include "hgt_eu.h"
#include "hgt_regs.h"
#if HGT_GEN == 8
#include "hgt_kernels8.h"
#else
#include "hgt_kernels.h"
#endif

namespace {
enum : uint32_t {                       // offsets in the buffer
	KERNEL1 = 0x1000, KERNEL2 = 0x1800, DESC = 0x2000, CURBE = 0x2100, SLM_GROUPS = EU_SLMS, REST = EU_THREADS - SLM_GROUPS,
#if HGT_GEN == 8
	HALVES = 0x1040, MARKS_SIZE = 0x2000, MOCS = 0x78,      // MOCS: write-back, as Mesa has it (isl.c:218)
#else
	HALVES = 0xc00, MARKS_SIZE = 0x1000, // in the marks
#endif
};
static_assert(sizeof kClear <= KERNEL2 - KERNEL1 && sizeof kClearSlm <= DESC - KERNEL2, "programs");
struct Cs {
	uint32_t *p;
	void put(uint32_t v) { *p++ = v; }
#if HGT_GEN == 8
	void pipe(uint32_t f) { put(PIPE_CONTROL); put(f); put(0); put(0); put(0); put(0); }
	void walk(uint32_t desc, uint32_t groups) { put(GPGPU_WALKER | 13); put(desc); put(0); put(0); put(1 << 30); put(0); put(0); put(groups); put(0); put(0); put(1); put(0); put(1); put(0xffff); put(0xffffffff); }
	// general, stateless, surface, dynamic, indirect, instructions; the last four are sizes: no bounds
	void bases(uint32_t va)
	{
		put(STATE_BASE_ADDRESS | 14);
		put(va | MOCS << 4 | 1); put(0); put(MOCS << 16);
		for (int i = 0; i < 4; i++) { put(va | MOCS << 4 | 1); put(0); }
		for (int i = 0; i < 4; i++) put(0xfffff001);
	}
#else
	void pipe(uint32_t f) { put(PIPE_CONTROL); put(f); put(0); put(0); }
	void walk(uint32_t desc, uint32_t groups) { put(GPGPU_WALKER | 9); put(desc); put(1 << 30); put(0); put(groups); put(0); put(1); put(0); put(1); put(0xffff); put(0xffffffff); }
	void bases(uint32_t va)
	{
		put(STATE_BASE_ADDRESS | 8);
		for (int i = 0; i < 5; i++) put(va | 1);
		put(0); put(1); put(0); put(1);         // no bounds
	}
#endif
	void flush() { pipe(PC_RT_FLUSH | PC_DEPTH_FLUSH | PC_DC_FLUSH | PC_CS_STALL); }
	void invalidate() { pipe(PC_SCOREBOARD | PC_CS_STALL); pipe(PC_STATE_INV | PC_CONST_INV | PC_INSN_INV); }
};
} // namespace

uint32_t hgtClearJob(uint32_t *batch, uint32_t *b, uint32_t va, uint32_t mark, uint32_t looks, uint32_t rest, uint32_t random)
{
	const uint32_t TABLE = (random % 64) * 32, SURF = 0x800 + (random >> 6) % 32 * 64;
	auto at = [b](uint32_t off) { return b + off / 4; };
	for (uint32_t i = 0; i < sizeof kClear / 4; i++) at(KERNEL1)[i] = kClear[i];
	for (uint32_t i = 0; i < sizeof kClearSlm / 4; i++) at(KERNEL2)[i] = kClearSlm[i];
	uint32_t *d = at(DESC);                                 // each: one register of constants, one thread
#if HGT_GEN == 8
	d[0] = KERNEL2; d[4] = TABLE | 1; d[5] = 1 << 16; d[6] = 16 << 16 | 1;
	d[8] = KERNEL1; d[12] = TABLE | 1; d[13] = 1 << 16; d[14] = 1;
#else
	d[0] = KERNEL2; d[3] = TABLE | 1; d[4] = 1 << 16; d[5] = 16 << 16 | 1;     // with 64 KB of local memory
	d[8] = KERNEL1; d[11] = TABLE | 1; d[12] = 1 << 16; d[13] = 1;
#endif
	*at(TABLE) = SURF;
	uint32_t *s = at(SURF);                                 // a buffer of raw bytes
	s[0] = 4u << 29 | 0x1ff << 18; s[2] = ((MARKS_SIZE - 1) >> 7) << 16 | ((MARKS_SIZE - 1) & 0x7f);
#if HGT_GEN == 8
	s[0] |= 1 << 16 | 1 << 14; s[1] = MOCS << 24; s[8] = va + EU_MARKS;      // alignments of 4, as Mesa has them for buffers
#else
	s[1] = va + EU_MARKS;
#endif
	s[7] = 4 << 25 | 5 << 22 | 6 << 19 | 7 << 16;
	uint32_t *c = at(CURBE);
	c[0] = 0; c[1] = mark; c[2] = looks; c[3] = REST - 1; c[4] = rest;

	Cs o{batch};
	o.flush(); o.invalidate();
	o.put(PIPELINE_SELECT | 2); o.put(0);
	o.bases(va);
	o.invalidate();
#if HGT_GEN == 8
	o.put(MEDIA_VFE_STATE | 7); o.put(0); o.put(0); o.put((EU_THREADS - 1) << 16 | 2 << 8 | 1 << 7 | 1 << 6); o.put(0); o.put(2 << 16 | 2); o.put(0); o.put(0); o.put(0);     // all slices; no scratch memory
#else
	o.put(MEDIA_VFE_STATE | 6); o.put(0); o.put((EU_THREADS - 1) << 16 | 1 << 7 | 1 << 6 | 1 << 2); o.put(0); o.put(2); o.put(0); o.put(0); o.put(0);
#endif
	o.put(MEDIA_CURBE_LOAD | 2); o.put(0); o.put(64); o.put(CURBE);
	o.put(MEDIA_INTERFACE_DESCRIPTOR_LOAD | 2); o.put(0); o.put(64); o.put(DESC);
	o.walk(0, SLM_GROUPS);
	o.walk(1, REST);
	o.put(MEDIA_STATE_FLUSH); o.put(0);
	o.flush();
	o.bases(0);                                             // these stay in the next client's register image: always the same there
	o.invalidate();
	o.put(MI(OP_BATCH_END, 0)); o.put(0);
	return (uint32_t)(o.p - batch) * 4;
}

uint32_t hgtClearSeen(const volatile uint32_t *b, uint32_t mark)
{
	const volatile uint32_t *m = b + EU_MARKS / 4;
	uint32_t n = 0;
#if HGT_GEN == 8
	// each place by itself: slice, subslice, unit, thread (sr0). A count alone would also be right if one thread said another's name
	for (uint32_t i = 0; i < 1024; i++) if (m[i] == mark) n = (i >> 7 & 3) < 3 && (i >> 3 & 15) < 8 && (i & 7) < 7 ? n + 1 : n | EU_ODD;      // slice from bit 9
	for (uint32_t i = 0; i < 16; i++) if (m[HALVES / 4 + i] == mark) n = i >> 2 < 2 && (i & 3) < 3 ? n + (1 << 16) : n | EU_ODD;
#else
	for (uint32_t i = 0; i < 256; i++) n += m[i] == mark;
	for (uint32_t i = 0; i < EU_SLMS; i++) n += (m[HALVES / 4 + i] == mark) << 16;
#endif
	return n;
}
