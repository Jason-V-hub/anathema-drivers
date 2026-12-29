// Test only, Broadwell: one program leaves a pattern in every register and every subslice's shared local memory, another one looks for it. Both are the driver's clearing job
// (hgt_eu.cpp) with something changed: "leave" fills with the pattern and not with 0, "look" has the programs of shaders/look8*.asm. SPDX-License-Identifier: MIT
#pragma once
#include "../hgt_eu.h"
#include "../hgt_regs.h"
#include "marks_kernels8.h"
enum : uint32_t { MARKS_KERNEL1 = 0x1000, MARKS_KERNEL2 = 0x1800, MARKS_DESC = 0x2000, MARKS_CURBE = 0x2100, MARKS_ID = 0x5a5a5a5a };       // the first four: as in hgt_eu.cpp, checked in marksJob
static_assert(sizeof kLook <= 0x800 && sizeof kLookSlm <= 0x800, "programs");
// b: EU_PAGES pages, at va. Bytes of the batch, 0: hgt_eu.cpp has another layout now
static inline uint32_t marksJob(uint32_t *batch, uint32_t *b, uint32_t va, uint32_t pattern, bool look)
{
	for (uint32_t i = 0; i < EU_PAGES * 1024; i++) b[i] = 0;
	const uint32_t bytes = hgtClearJob(batch, b, va, MARKS_ID, 20000, 64, 0);
	uint32_t *c = b + MARKS_CURBE / 4;
	if (b[MARKS_DESC / 4] != MARKS_KERNEL2 || b[MARKS_DESC / 4 + 8] != MARKS_KERNEL1 || c[0] || c[1] != MARKS_ID) return 0;
	c[0] = pattern;
	for (uint32_t i = 0; i < bytes / 4; i++) if (batch[i] == (STATE_BASE_ADDRESS | 14)) batch[i + 1] &= 0xfff;      // general state begins at 0 for a client (hgt_parse.cpp); nothing here uses it
	if (!look) return bytes;
	for (uint32_t i = 0; i < 0x800 / 4; i++) {
		b[MARKS_KERNEL1 / 4 + i] = i < sizeof kLook / 4 ? kLook[i] : 0;
		b[MARKS_KERNEL2 / 4 + i] = i < sizeof kLookSlm / 4 ? kLookSlm[i] : 0;
	}
	return bytes;
}
struct MarksSeen { uint32_t threads, slms, regs, words, hit; };       // looked at; registers and dwords of local memory with the pattern in them; threads that had any
static inline MarksSeen marksSeen(const volatile uint32_t *b)
{
	const volatile uint32_t *m = b + EU_MARKS / 4;
	MarksSeen s = {};
	for (uint32_t i = 0; i < 1024; i++) if (m[i]) { s.threads++; s.regs += m[i] - 1; s.hit += m[i] > 1; }
	for (uint32_t i = 0; i < 16; i++) if (m[0x410 + i]) { s.slms++; s.words += m[0x410 + i] - 1; }
	return s;
}
