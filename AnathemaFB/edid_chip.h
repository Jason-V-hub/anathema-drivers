// SPDX-License-Identifier: MIT
#pragma once
// edid_chip.h: for host tests, screens behind a made-up DCN 2.1: the AUX channels and the data lines (DDC) with an EDID at their end, and faults.
// Strict: a request without the right to the channel, over a pad in the wrong mode or from a stopped channel gets no answer.
#include <stdint.h>
#include <string.h>

struct EdidChip {
	static const uint32_t SEG = 0x34c0;
	uint32_t *regs, size;                       // dwords
	uint8_t edid[5][512]; uint32_t has[5];      // bytes; 0: nobody there
	bool told, endless, stuck, fwOwns, nack, defer, dumb, garbled, deadClock;
	uint32_t defers, atMost, dieAt;             // so many "later" first; most bytes in one answer (0: 16); every register all ones from this access on
	// a screen's own ways. Times are of `clock`, 0: never
	const uint64_t *clock; uint64_t deafUntil, nackUntil, unpluggedUntil;
	uint32_t i2cUs;                             // for each byte on its own I2C: "later" until it is through; a write sent again starts over, one asked about doesn't
	uint32_t empties, nacks;                    // so many "yes" without a byte before each read; so many "no" first
	int onlyDefer;                              // what `defers` says: 0 both in turn, else this code
	bool wantsStart, wroteSoFar, chipBits, moves;   // the address alone must come first; writes answered with "0 bytes so far", and nothing else works until it is asked how far they are; the "too short" bit is always on; a read of the data register moves its index on
	uint32_t extra;                             // a broken answer: so many bytes more than asked for
	bool halfWritten;
	uint32_t takesUs; uint64_t doneAt;          // an answer is there only so long after the request; giving the channel back before that is a fault
	uint64_t busyTo; uint32_t busyFor, emptyLeft; uint8_t startedAt[5];
	uint32_t asked, starts, startsAt[5], writes, badWrites;
	uint8_t fifo[32], back[32]; uint32_t at, n;    // what is sent and what came back stand apart: AMD's order writes the index before the read bit
	 uint8_t ptr[5], seg[5]; bool open[5];
	uint8_t q[160]; uint32_t qn, qr;

	uint32_t &R(uint32_t o) { return regs[SEG + o]; }
	void clear() { uint32_t *r = regs, s = size; memset(this, 0, sizeof *this); regs = r; size = s; memset(ptr, 77, sizeof ptr); }
	// the picture goes out by transmitter `port`, fed by front end `fe` from pipe `otg`
	void light(int port, int fe, int otg, int mode) { R(0x20b0 + 0x100 * port) = 0x101; R(0x20af + 0x100 * port) = 0x100u << fe | (uint32_t)mode << 16; R(0x2068 + 0x100 * fe) = 0x400 | otg; if (mode == 0) pad(port); }
	void pad(int l) { R(0x28d0 + 4 * l) = 0x11010; R(0x1f50 + 0x1c * l) = 1; }
	bool dead() { asked++; return dieAt && asked >= dieAt; }
	uint32_t read(uint32_t r)
	{
		if (dead()) { told = true; return 0xffffffffu; }
		const uint32_t o = r - SEG;
		if (r < SEG || o >= 0x3000) return regs[r];
		if (o >= 0x1f50 && o < 0x1f50 + 5 * 0x1c && (o - 0x1f50) % 0x1c == 6) {
			if (regs[r] & 1) return back[at++ & 31] << 8 | 1;
			if (moves && !(regs[r] & 0x80000000u)) at++;
			return moves ? (regs[r] & ~0x1f0000u) | (at & 31) << 16 : regs[r];
		}
		if (takesUs && o >= 0x1f50 && o < 0x1f50 + 5 * 0x1c && (o - 0x1f50) % 0x1c == 4 && *clock < doneAt) return 0;
		if (o == 0x1eb2 && regs[r] & 1) return (qr < sizeof q ? q[qr++] : 0) << 8 | 1;
		return regs[r];
	}
	void write(uint32_t r, uint32_t v)
	{
		writes++;
		if (dead()) { badWrites += told; return; }      // not before a read has shown it
		const uint32_t o = r - SEG;
		if (r < SEG || o >= 0x3000) { regs[r] = v; return; }
		if (o >= 0x1f50 && o < 0x1f50 + 5 * 0x1c) { aux((o - 0x1f50) / 0x1c, (o - 0x1f50) % 0x1c, v); return; }
		if (o >= 0x1e98 && o <= 0x1eb2) { ddc(o, v); return; }
		if (o < 0x28d0 || o > 0x291d) if (o != 0x28ff) badWrites++;        // nothing else is the reader's business
		regs[r] = v;
	}
	void aux(uint32_t l, uint32_t k, uint32_t v)
	{
		uint32_t *b = &R(0x1f50 + 0x1c * l);
		switch (k) {
		case 0: b[0] = (v & ~0x20u) | (v & 0x10 ? 0x20 : 0); return;
		case 2: if (takesUs && v & 0x20000 && *clock < doneAt) badWrites++;
			if (v & 0x20000) b[2] = fwOwns ? 8 : 0; else if (v & 0x10000) b[2] = fwOwns ? 8 : 0x10004; return;
		case 3: if (v & 2) b[4] = 0; return;
		case 6: if (v & 0x80000000u) at = (v >> 16) & 31;
			b[6] = v; if (!(v & 1)) { fifo[at++ & 31] = (uint8_t)(v >> 8); } return;
		case 1: b[1] = v & ~1u; if (v & 1) go(l, (v >> 16) & 31); return;
		default: b[k] = v;
		}
	}
	void answer(uint32_t l, uint8_t code, const uint8_t *d, uint32_t k) { back[0] = code; if (k) memcpy(back + 1, d, k); n = 1 + k; R(0x1f54 + 0x1c * l) = 1 | n << 24 | (garbled ? 0x4000 : 0) | (chipBits ? 0x1000 : 0); }
	void go(uint32_t l, uint32_t bytes)
	{
		starts++; startsAt[l]++; doneAt = clock ? *clock + takesUs : 0;
		if (stuck) return;
		const uint32_t cmd = fifo[0] & 0xf0, addr = fifo[2], want = bytes > 3 ? fifo[3] + 1 : 0;
		if (!has[l] || dumb || !(R(0x1f50 + 0x1c * l) & 1) || !(R(0x28d0 + 4 * l) & 0x10000) || (R(0x1f52 + 0x1c * l) & 0xc) != 4) { R(0x1f54 + 0x1c * l) = 0x81; return; }
		const uint64_t now = clock ? *clock : 0;
		if (now < unpluggedUntil) { R(0x1f54 + 0x1c * l) = 0x201; return; }
		if (now < deafUntil) { R(0x1f54 + 0x1c * l) = 0x81; return; }
		if (defer || defers) { if (defers) defers--; answer(l, onlyDefer ? (uint8_t)onlyDefer : defers & 1 ? 0x80 : 0x20, 0, 0); return; }
		if (nacks) { nacks--; answer(l, nacks & 1 ? 0x40 : 0x10, 0, 0); return; }
		if (now < nackUntil) { answer(l, 0x40, 0, 0); return; }
		const bool stop = !want && !(cmd & 0x40);
		if (wantsStart && want && startedAt[l] != (addr | (cmd & 0x10 ? 0x80 : 0))) { answer(l, 0x40, 0, 0); return; }
		if (!want) startedAt[l] = stop ? 0 : (uint8_t)(addr | (cmd & 0x10 ? 0x80 : 0));
		if (cmd & 0x20) { if (now < busyTo) answer(l, 0x80, 0, 0); else { busyFor = 0; halfWritten = false; answer(l, 0, 0, 0); } return; }
		if (halfWritten && want) { answer(l, 0x40, 0, 0); return; }
		if (i2cUs && want) {
			const uint32_t job = 1 + want + (cmd & 0x50) * 256 + (cmd & 0x10 ? ptr[l] * 65536u : 0);
			if (!(cmd & 0x10) || busyFor != job) { busyFor = job; busyTo = now + i2cUs * (1 + want); if (!(cmd & 0x10)) (addr == 0x30 ? seg : ptr)[l] = fifo[4]; }
			if (now < busyTo) { answer(l, 0x80, 0, 0); return; }
			busyFor = 0;
		}
		if (cmd & 0x10 && want && empties) { if (emptyLeft) { emptyLeft--; answer(l, 0, 0, 0); return; } emptyLeft = empties; }
		if (nack || (addr != 0x50 && addr != 0x30)) { answer(l, 0x40, 0, 0); return; }
		open[l] = cmd & 0x40;
		if (!(cmd & 0x10)) { if (bytes != (want ? 4 + want : 3)) { answer(l, 0x40, 0, 0); return; } if (addr == 0x30) seg[l] = fifo[4]; else if (want) ptr[l] = fifo[4]; const uint8_t none = 0; if (want && wroteSoFar) { halfWritten = true; answer(l, 0, &none, 1); } else answer(l, 0, 0, 0); return; }
		uint8_t d[20] = {}; uint32_t k = atMost && atMost < want ? atMost : want;
		for (uint32_t i = 0; i < k; i++) { const uint32_t a = seg[l] * 256u + ptr[l]++; d[i] = a < has[l] ? edid[l][a] : endless ? edid[l][128 + a % 128] : 0xff; }
		if (!(cmd & 0x40)) seg[l] = 0;
		answer(l, 0, d, want ? k + extra : 0);
	}
	void ddc(uint32_t o, uint32_t v)
	{
		if (o == 0x1eb2) { if (v & 0x80000000u) qn = qr = (v >> 16) & 0x3ff; if (!(v & 1) && qn < sizeof q) q[qn++] = (uint8_t)(v >> 8); R(o) = v; return; }
		if (o == 0x1e99) { R(o) = v & 0x200000 ? 0 : v & 0x100000 ? 0x100004 : v; return; }
		if (o != 0x1e98) { R(o) = v; return; }
		R(o) = v & ~0xbu;
		if (v & 8) R(0x1e9b) = 0;
		if (!(v & 1)) return;
		starts++;
		const uint32_t l = (v >> 8) & 7, parts = ((v >> 20) & 3) + 1;
		if (stuck) { R(0x1e9b) = 1; return; }
		if (l > 4 || !has[l] || nack || R(0x28d0 + 4 * l) & 0x10000 || !(R(0x291d) & 0x1000u << l) || !(R(0x1ea3 + 2 * l) & 0x40) || (R(0x1e99) & 0xc) != 4) { R(0x1e9b) = 0x104; return; }
		uint32_t i = 0, sg = 0, off = 0;
		for (uint32_t p = 0; p < parts; p++) {
			const uint32_t to = q[i++], cnt = (R(0x1eae + p) >> 16) & 0x3ff;
			if (!!(R(0x1eae + p) & 0x2000) != (p == parts - 1)) { R(0x1e9b) = 0x104; return; }
			if (to == 0x60) sg = q[i++]; else if (to == 0xa0) off = q[i++];
			else for (uint32_t k = 0; k < cnt && i + k < sizeof q; k++) { const uint32_t a = sg * 256 + off + k; q[i + k] = a < has[l] ? edid[l][a] : 0xff; }
		}
		R(0x1e9b) = 4;
	}
	// a made-up panel; `w` x `h`, mm of a 14 inch one
	static void fix(uint8_t *b) { uint8_t s = 0; for (int i = 0; i < 127; i++) s += b[i]; b[127] = (uint8_t)-s; }
	void screen(int l, uint32_t w, uint32_t h, uint32_t blocks)
	{
		uint8_t *e = edid[l]; memset(e, 0, 512);
		static const uint8_t head[] = {0, 255, 255, 255, 255, 255, 255, 0, 0x05, 0xe3, 0x34, 0x12, 1, 0, 0, 0, 1, 30, 1, 4, 0xa5, 30, 19, 0x78, 2};
		memcpy(e, head, sizeof head); memset(e + 38, 1, 16);
		uint8_t *d = e + 54; const uint32_t hb = 160, vb = 46, khz = (w + hb) * (h + vb) / 1000 * 60, mmw = 302, mmh = 189;
		d[0] = (uint8_t)(khz / 10); d[1] = (uint8_t)(khz / 10 >> 8); d[2] = (uint8_t)w; d[3] = hb; d[4] = (uint8_t)(w >> 8 << 4); d[5] = (uint8_t)h; d[6] = vb; d[7] = (uint8_t)(h >> 8 << 4);
		d[8] = 48; d[9] = 32; d[10] = 3 << 4 | 6; d[12] = (uint8_t)mmw; d[13] = (uint8_t)mmh; d[14] = (uint8_t)(mmw >> 8 << 4); d[17] = 0x18;
		e[126] = (uint8_t)(blocks - 1); fix(e);
		for (uint32_t i = 1; i < blocks; i++) { e[128 * i] = 2; e[128 * i + 1] = 3; e[128 * i + 2] = 4; e[128 * i + 9] = (uint8_t)i; fix(e + 128 * i); }
		has[l] = 128 * blocks;
	}
};
