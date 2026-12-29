// SPDX-License-Identifier: MIT
// Broadwell: a fence register, which makes a tiled picture look like a linear one to the CPU.
//
// Registers and the order of writing: i915's gt/intel_ggtt_fencing.c as OpenBSD ships it (f775298). Copyright © 2008-2015 Intel
// Corporation, MIT; the licence is the one at the top of idisp.cpp.
//
// MacBooks' firmware leaves an X tiled picture: 512 bytes by 8 rows are a page. The plane reads it that way, and whoever writes
// through the aperture inside a fence's range is translated. So a tiled picture is taken only with a fence that covers all of it with
// the plane's own row bytes, and the fence is part of the picture from then on: a sleep or a reset of the 3D engine empties it, and
// drawing without it would tear every row apart. What goes past the aperture (a copy by the memory's own pages) has to tile itself.
#pragma once
#include "idisp.h"

namespace idi {

const uint32_t FENCES = 32, FENCE = 0x100000, TILECTL = 0x101000, DISP_ARB = 0x45000;
const uint32_t FENCE_VALID = 1, FENCE_Y = 2, TILED = 1u << 10;             // TILED: PLANE_CTL

inline uint32_t fenceRd(const IDIO &io, uint32_t n, bool hi) { return io.rd(io.ctx, FENCE + 8 * n + (hi ? 4 : 0)); }

// the bytes a tiled picture takes: whole rows of tiles, 8 lines each
inline uint64_t tiledBytes(uint32_t stride, uint32_t rows) { return (uint64_t)stride * ((rows + 7) & ~7u); }

// does a fence other than `but` touch these bytes of the aperture? A chip that doesn't answer: yes
inline bool fenceOver(const IDIO &io, uint64_t from, uint64_t len, uint32_t but = FENCES)
{
	for (uint32_t n = 0; n < FENCES; n++) {
		const uint32_t lo = fenceRd(io, n, false);
		if (lo == ~0u) return true;
		if (n == but || !(lo & FENCE_VALID)) continue;
		if ((lo & ~0xfffu) < from + len && from < (uint64_t)(fenceRd(io, n, true) & ~0xfffu) + 4096) return true;
	}
	return false;
}

// the fence of a tiled picture: nullptr and *f, or why there is none that will do. Only reads
inline const char *fenceFor(const IDIO &io, uint32_t surf, uint32_t stride, uint32_t tileOff, uint32_t rows, IDFence *f)
{
	*f = {};
	const uint32_t ctl = io.rd(io.ctx, TILECTL), arb = io.rd(io.ctx, DISP_ARB);
	if (ctl == ~0u || arb == ~0u) return "the chip doesn't answer";
	if (ctl & 1 || arb & 1u << 13) return "its tiles are swizzled";
	if (tileOff) return "its picture begins inside a tile";
	if (!stride || stride % 512 || !rows) return "its rows aren't whole tiles";
	const uint64_t len = tiledBytes(stride, rows);
	const char *why = "its picture is tiled and no fence covers it";
	for (uint32_t n = 0; n < FENCES; n++) {
		const uint32_t lo = fenceRd(io, n, false), hi = fenceRd(io, n, true);
		if (lo == ~0u || hi == ~0u) return "the chip doesn't answer";
		const uint32_t from = lo & ~0xfffu;
		if (!(lo & FENCE_VALID) || from > surf || (uint64_t)(hi & ~0xfffu) + 4096 < surf + len) continue;
		if (lo & FENCE_Y) { why = "its fence is for Y tiles"; continue; }
		if (((hi & 0xfff) + 1) * 128 != stride) { why = "its fence has other row bytes"; continue; }
		if ((surf - from) % (stride * 8)) { why = "its fence begins inside a row of tiles"; continue; }
		if (fenceOver(io, surf, len, n)) return "two fences cover its picture";
		*f = {lo, hi, 0, (uint8_t)n, true};
		for (uint32_t k = 0; k < FENCES; k++) if (fenceRd(io, k, false) & FENCE_VALID) f->all |= 1u << k;
		return nullptr;
	}
	return why;
}

// the fence as it was, before anything draws: after a sleep, a reset, the display's own rest. Writes only what differs, nothing to a chip
// that is gone. A fence that wasn't there at the start goes: it might lie on a linear screen of ours. false: it doesn't hold
inline bool fenceBack(const IDIO &io, const IDFence &f)
{
	if (!f.used) return true;
	auto post = [&](uint32_t r) { (void)io.rd(io.ctx, r); };
	for (uint32_t n = 0; n < FENCES; n++) {
		const uint32_t at = FENCE + 8 * n;
		const bool mine = n == f.num;
		for (int i = 0;; i++) {
			const uint32_t lo = fenceRd(io, n, false);
			if (lo == ~0u) return false;
			if (mine ? lo == f.lo && fenceRd(io, n, true) == f.hi : !(lo & FENCE_VALID) || f.all >> n & 1) break;
			if (i == 3) return false;
			io.wr(io.ctx, at, 0);                      // never valid with half of the new values
			post(at);
			if (!mine) continue;
			io.wr(io.ctx, at + 4, f.hi);
			post(at + 4);
			io.wr(io.ctx, at, f.lo);
			post(at);
		}
	}
	return true;
}

} // namespace idi
