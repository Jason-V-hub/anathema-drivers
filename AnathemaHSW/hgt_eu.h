// Work for all of the execution units at once: clears every register, all shared local memory and the URB, so that the next
// client finds nothing of the one before. SPDX-License-Identifier: MIT
#pragma once
#include <stdint.h>
// page 0: the tables, 1: programs, 2: descriptors and constants, from 3 on: marks. EU_SLMS: subslices, each with 64 KB of local memory
#if HGT_GEN == 8
enum { EU_PAGES = 5, EU_THREADS = 336, EU_SLMS = 6, EU_MARKS = 0x3000 };       // GT3: 2 slices of 3 subslices of 8 units of 7 threads (Mesa, intel_device_info.c)
#ifndef HGT_CLEAR_PROVEN
#define HGT_CLEAR_PROVEN 0              // 1 only once the job has been seen to clear a real Broadwell: until then the engine is for one program (hgtOpen). Host tests set it
#elif HGT_CLEAR_PROVEN && defined(KERNEL)
#error "nobody has seen the clearing job work on a real Broadwell yet"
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
uint32_t hgtClearSeen(const volatile uint32_t *b, uint32_t mark);
enum : uint32_t { EU_ALL = (uint32_t)EU_SLMS << 16 | EU_THREADS, EU_ODD = 1u << 31 };
