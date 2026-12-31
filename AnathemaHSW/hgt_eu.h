// Work for all of the execution units at once: clears every register, all shared local memory and the URB, so that the next
// client finds nothing of the one before. SPDX-License-Identifier: MIT
#pragma once
#include <stdint.h>
// page 0: the tables, 1: programs, 2: descriptors and constants, from 3 on: marks. EU_SLMS: subslices, each with 64 KB of local memory
#if HGT_GEN == 8
enum { EU_PAGES = 5, EU_THREADS = 336, EU_SLMS = 6, EU_MARKS = 0x3000 };       // GT3: 2 slices of 3 subslices of 8 units of 7 threads (Mesa, intel_device_info.c)
#ifndef HGT_CLEAR_PROVEN
// Seen on a real HD 6000 (MacBookAir7,2, 2026-12-30, test build AnathemaBDW-MARKS-TEST-NEVER-SHIP): without the job a second client found 42000 registers in 336 threads and
// 98304 dwords of local memory of the first, with it none. 0: the engine is for one program (hgtOpen), host tests still build that
#define HGT_CLEAR_PROVEN 1
#endif
#else
enum { EU_PAGES = 4, EU_THREADS = 140, EU_SLMS = 2, EU_MARKS = 0x3000 };
#endif
// Writes the job: its commands to batch, what they need to b, EU_PAGES of zeroed memory that the client has at va (4 KB aligned). Returns the
// length of the commands in bytes. mark: not 0. random: where the tables go. looks: how often a thread looks whether the last one has started, before it gives up;
// rest: turns between two looks
uint32_t hgtClearJob(uint32_t *batch, uint32_t *b, uint32_t va, uint32_t mark, uint32_t looks, uint32_t rest, uint32_t random);
// After the job: how many hardware threads had it; 1 << 16 is added for each half slice (Gen8: subslice) whose local memory was cleared.
// Gen8: a mark at a place that no thread of a GT3 has makes it EU_ODD, whatever else is there
#if HGT_GEN == 8
// A thread's mark lies at sr0's bits 15 to 8 and 2 to 0: slice, subslice, unit, thread (Broadwell PRM vol 7, "sr0"). A subslice's eight units are two rows of four with the numbers 0 to 3 and
// 8 to 11, not 0 to 7 (PRM vol 2c, TDL_THR_PF_STATUS0 and 1, "Row0, EU3" to "Row1, EU0"; i915's names CHV_EU08_PG_ENABLE to CHV_EU311_PG_ENABLE, gt/intel_gt_regs.h, MIT; seen on an HD 530)
enum { EU_PLACES = 2048, EU_FLAG = 0x400, EU_SLM_AT = 0x410 };          // dwords in the marks: all that sr0 can name, and in it the last thread's start flag and 16 for the local memories
enum EuPlace { EU_NONE, EU_THREAD, EU_LOCAL, EU_START };
static inline EuPlace euPlace(uint32_t i)
{
	if (i == EU_FLAG) return EU_START;
	if (i >= EU_SLM_AT && i < EU_SLM_AT + 16) return (i & 15) >> 2 < 2 && (i & 3) < 3 ? EU_LOCAL : EU_NONE;
	return i < 1024 && (i >> 7 & 3) < 3 && !(i >> 3 & 4) && (i & 7) < 7 ? EU_THREAD : EU_NONE;             // slice from bit 9, subslice from 7, unit from 3
}
static inline uint32_t euSr0(uint32_t i) { return i >> 3 << 8 | (i & 7); }                               // what sr0 says for that place
#endif
uint32_t hgtClearSeen(const volatile uint32_t *b, uint32_t mark);
enum : uint32_t { EU_ALL = (uint32_t)EU_SLMS << 16 | EU_THREADS, EU_ODD = 1u << 31 };
