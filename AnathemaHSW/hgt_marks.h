// Test only, Broadwell (HGT_MARKS_TEST_NEVER_SHIP, hgt.h): does the clearing between two programs work? Four clients of the driver's own, one after another: one leaves a pattern in every register and all
// shared local memory (tests/marksjob.h), the next looks for it; first with the clearing taken out, then with it. No program has to be let in for that. The kext's test build runs this at its start, and
// tests/bdw_test.cpp runs the same lines on the simulated chip. SPDX-License-Identifier: MIT
#pragma once
#include "hgt.h"
#include "tests/marksjob.h"
enum { MARKS_GOOD, MARKS_WRONG, MARKS_STOPPED };        // wrong numbers alone are no danger, and the other half still says something; after a job without an answer nothing more is sent to the chip
// The caller holds the engine's lock. kept(): what has been said goes on the drive, before the next step is done
static int hgtMarksRun(Hgt *h, const HgtOwner &self, void (*kept)(), const volatile bool *ending)
{
	enum : uint32_t { VA = 0x400000, PATTERN = 0xb1a5f00d };
	const HgtOps &o = h->ops;
	int result = MARKS_GOOD;
	for (int i = 0; i < 4 && result != MARKS_STOPPED; i++) {
		const bool out = i < 2, look = i & 1;
		const char *how = out ? "clearing taken out" : "with the clearing";
		if (*ending) { o.log(o.ctx, "marks: stopped, the Mac shuts down"); result = MARKS_STOPPED; break; }
		o.log(o.ctx, "marks %d of 4 begins: %s, %s", i + 1, how, look ? "look" : "leave marks"); kept();
		hgtMarksKept = out;
		const uint64_t clears = h->st.clears, hangs = h->st.hangs, resets = h->st.resets;
		HgtMem m = {}; uint64_t seq; int e = HGT_ENOMEM;
		HgtSpace *s = o.alloc(o.ctx, EU_PAGES + 1, &m) ? hgtOpen(h, &e, self) : nullptr;
		if (s) e = hgtMap(h, s, VA, m.bus, EU_PAGES + 1);
		uint32_t *b = (uint32_t *)m.cpu;
		const uint32_t bytes = s && !e ? marksJob(b + EU_PAGES * 1024, b, VA, PATTERN, look) : 0;
		const HgtBatch batch = {VA + EU_PAGES * 4096, bytes};
		if (bytes) e = hgtSubmit(h, s, &batch, 1, &seq);
		if (!bytes || e) { o.log(o.ctx, "marks %d of 4: NOT SET UP (%d, %u bytes)", i + 1, e, bytes); result = MARKS_STOPPED; }
		else {
			while (!hgtIdle(h)) { hgtPump(h); o.delay(o.ctx, 10); }
			const uint64_t cleared = h->st.clears - clears;
			if (s->dead || h->lost || h->st.hangs != hangs || h->st.resets != resets) {
				o.log(o.ctx, "marks %d of 4: NO ANSWER (dead %d, lost %d, hangs %llu, resets %llu)", i + 1, s->dead, h->lost, (unsigned long long)(h->st.hangs - hangs), (unsigned long long)(h->st.resets - resets));
				result = MARKS_STOPPED;
			} else if (!look) {
				const uint32_t seen = hgtClearSeen(b, MARKS_ID);          // else "found nothing" could mean that nothing had been left
				const bool ok = seen == EU_ALL && (cleared != 0) == !out;
				o.log(o.ctx, "marks %d of 4: %s%s: left in %u threads and %u local memories, %llu clearings before", i + 1, ok ? "" : "WRONG, ", how, seen & 0xffff, seen >> 16 & 0x7fff, (unsigned long long)cleared);
				if (!ok) result = MARKS_WRONG;
			} else {
				const MarksSeen n = marksSeen(b);
				const bool ok = n.threads == EU_THREADS && n.slms == EU_SLMS && (cleared != 0) == !out
				             && (out ? n.hit == EU_THREADS && n.regs >= EU_THREADS * 110 && n.words == EU_SLMS * 16384 : !n.hit && !n.regs && !n.words);
				o.log(o.ctx, "marks %d of 4: %s%s: looked at %u threads, %u local memories, found %u registers in %u threads, %u dwords, %llu clearings before", i + 1, ok ? "" : "WRONG, ", how, n.threads, n.slms, n.regs, n.hit, n.words, (unsigned long long)cleared);
				if (!ok) result = MARKS_WRONG;
			}
		}
		kept();
		if (s) hgtClose(h, s);
		if (m.cpu) o.free(o.ctx, &m);
	}
	hgtMarksKept = false;
	o.log(o.ctx, "marks: %s", result == MARKS_GOOD ? "found without the clearing, none with it" : result == MARKS_WRONG ? "NOT AS EXPECTED, see above" : "STOPPED, nothing more is sent to the chip"); kept();
	return result;
}
