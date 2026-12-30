// The execution units of a simulated Broadwell GT3, for the few instructions of shaders/clear8*.asm and look8*.asm: runs the assembled programs themselves, so that a register nobody wrote keeps
// what the last thread at that place left in it. Encodings: Mesa's elk_inst.h (MIT, Copyright (c) 2014 Intel Corporation). Not simulated: sizes and dependencies of
// the pipeline, caches, the URB (its messages do nothing), and whether the chip loads or keeps registers in ways the manual doesn't tell. SPDX-License-Identifier: MIT
#pragma once
#include <stdint.h>
#include <functional>
#include <vector>
struct Eus {
	enum { PLACES = 336, PER = 56, SLM_WORDS = 16384 };
	struct Regs { uint32_t g[128][8], arf[256][8]; };
	struct Thread { int place; std::vector<uint32_t> code; std::function<uint32_t *(uint64_t, bool)> mem; uint32_t bytes = 0; bool slm = false; uint32_t ip = 0; };
	std::vector<Regs> at = std::vector<Regs>(PLACES);
	std::vector<uint32_t> slm = std::vector<uint32_t>(6 * SLM_WORDS);
	const char *wrong = nullptr;

	// sr0 as a real chip has it: a subslice's eight units are two rows of four, numbers 0 to 3 and 8 to 11. Seen on an HD 530 (Gen9, the same sr0) and in the numbers of a real HD 6000
	// (2026-12-30: a driver that expected 0 to 7 found 168 of 336 threads and one at an odd place); PRM Broadwell vol 2c, TDL_THR_PF_STATUS0 and 1: "Row0, EU3" to "Row1, EU0"
	static uint32_t sr(int place) { const int ss = place / PER, t = place % PER, u = t / 7; return (ss / 3) << 14 | (ss % 3) << 12 | ((u & 4) << 1 | (u & 3)) << 8 | t % 7; }
	void no(const char *w) { if (!wrong) wrong = w; }
	static int size(uint32_t type) { return type < 2 ? 4 : 2; }
	uint8_t *reg(Regs &r, uint32_t file, uint32_t n, uint32_t byte)
	{
		n += byte / 32; byte %= 32;
		if (file == 1 && n < 128) return (uint8_t *)r.g[n] + byte;
		if (file == 0 && n < 256) return (uint8_t *)r.arf[n] + byte;
		no("a register that doesn't exist"); return (uint8_t *)r.arf[0];
	}
	uint32_t load(Regs &r, uint32_t file, uint32_t type, uint32_t w, uint32_t imm, uint32_t i)        // w: the operand's 25 bits of register and region
	{
		if (file == 3) return type == 6 ? (uint32_t)((int32_t)(imm << (28 - i % 8 * 4)) >> 28) : type == 2 ? imm & 0xffff : type < 2 ? imm : (no("an immediate of another type"), 0);
		if (type > 2) no("a type that isn't simulated");
		const uint32_t hs = w >> 16 & 3 ? 1u << ((w >> 16 & 3) - 1) : 0, vs = w >> 21 & 15 ? 1u << ((w >> 21 & 15) - 1) : 0, width = 1u << (w >> 18 & 7);
		uint32_t n = w >> 5 & 255, b = w & 31;
		if (w & 3 << 13) no("negated operands");
		if (w >> 15 & 1) { const uint32_t a = ((uint16_t *)r.arf[0x10])[w >> 9 & 15]; if (w & 0x1ff) no("an offset to a0"); n = a / 32; b = a % 32; }
		const uint8_t *p = reg(r, file, n, b + (i / width * vs + i % width * hs) * size(type));
		return size(type) == 4 ? *(const uint32_t *)p : *(const uint16_t *)p;
	}
	uint32_t *word(Thread &t, uint32_t table, uint32_t a, bool write)
	{
		if (a & 3) no("an address between two dwords");
		if (table == 0xfe) { if (t.slm && a < SLM_WORDS * 4) return &slm[t.place / PER * SLM_WORDS + a / 4]; no("local memory that the group hasn't got"); return nullptr; }
		if (table) no("a surface that isn't simulated");
		return a < t.bytes ? t.mem(a, write) : nullptr;
	}
	bool step(Thread &t)                                    // false: it has ended
	{
		Regs &r = at[t.place];
		if (t.ip / 4 + 4 > t.code.size() || t.ip % 16) { no("a program that runs over its end"); return false; }
		const uint32_t *d = &t.code[t.ip / 4], op = d[0] & 127, n = 1u << (d[0] >> 21 & 7), pred = d[0] >> 16 & 15, cond = d[0] >> 24 & 15;
		t.ip += 16;
		if (op == 126) return true;
		if (d[0] & (1u << 31 | 1 << 29 | 1 << 20 | 1 << 8) || !(d[1] & 4) || n > 16) { no("a form of instruction that isn't simulated"); return false; }
		uint16_t &flag = ((uint16_t *)r.arf[0x30 + (d[1] >> 1 & 1)])[d[1] & 1];
		const uint16_t was = flag;
		auto on = [&](uint32_t i) { return pred == 0 || (pred == 1 ? was >> i & 1 : pred == 8 ? (was >> (i & ~7u) & 255) != 0 : (no("a predicate that isn't simulated"), false)); };
		const uint32_t sf = d[1] >> 9 & 3, st = d[1] >> 11 & 15, s1f = d[2] >> 25 & 3, s1t = d[2] >> 27 & 15;
		if (op == 32) { if (s1f != 3) no("a jump by a register"); if (on(0)) t.ip += d[3]; return true; }
		if (op == 49 ) {
			const uint32_t s = d[2] >> 5 & 255, m = d[3], to = d[1] >> 21 & 255;
			if (cond == 7) { if (!(m >> 31)) no("a message to the spawner that isn't the end"); return false; }
			if (cond == 6) return true;                     // URB
			if (cond != 12) { no("a message that isn't simulated"); return true; }
			const uint32_t kind = m >> 14 & 31, mode = m >> 12 & 3, ch = mode == 1 ? 16 : 8;
			if ((kind != 1 && kind != 9) || !mode || mode == 3 || ch != n || m >> 19 & 1) { no("a memory message of another form"); return true; }
			uint32_t slot = 0;
			for (uint32_t c = 0; c < 4; c++) if (!(m >> (8 + c) & 1)) {
				for (uint32_t i = 0; i < ch; i++) if (uint32_t *p = word(t, m & 255, *(uint32_t *)reg(r, 1, s, i * 4) + c * 4, kind == 9)) {
					if (kind == 9) *p = *(uint32_t *)reg(r, 1, s + ch / 8 * (1 + slot), i * 4); else *(uint32_t *)reg(r, 1, to + ch / 8 * slot, i * 4) = *p; }
				slot++;
			}
			if ((m >> 25 & 15) != ch / 8 * (kind == 9 ? 1 + slot : 1) || (m >> 20 & 31) != (kind == 9 ? 0 : ch / 8 * slot)) no("a message of a wrong length");
			return true;
		}
		const uint32_t df = d[1] >> 3 & 3, dt = d[1] >> 5 & 15, hs = d[1] >> 29 & 3;
		if (dt > 2 || d[1] >> 31 || !hs) no("a destination that isn't simulated");
		uint32_t v[16] = {};
		for (uint32_t i = 0; i < n; i++) {
			const uint32_t a = load(r, sf, st, d[2], d[3], i), b = op == 1 ? 0 : load(r, s1f, s1t, d[3], d[3], i);
			switch (op) {
			case 1: v[i] = a; break;
			case 5: v[i] = a & b; break;
			case 8: v[i] = a >> (b & 31); break;
			case 9: v[i] = a << (b & 31); break;
			case 16: v[i] = a - b; break;
			case 64: v[i] = a + b; break;
			default: no("an instruction that isn't simulated"); return false;
			}
		}
		for (uint32_t i = 0; i < n; i++) if (on(i)) {
			if (cond) { if (cond > 2) no("a condition that isn't simulated"); flag = (flag & ~(1u << i)) | (uint32_t)((v[i] == 0) == (cond == 1)) << i; }
			if (op == 16 || (df == 0 && !(d[1] >> 21 & 255))) continue;
			uint8_t *p = reg(r, df, d[1] >> 21 & 255, (d[1] >> 16 & 31) + i * (1u << (hs - 1)) * size(dt));
			if (size(dt) == 4) *(uint32_t *)p = v[i]; else *(uint16_t *)p = (uint16_t)v[i];
		}
		return true;
	}
	void start(Thread &t, uint32_t group, const uint32_t *constants) { Regs &r = at[t.place]; for (int i = 0; i < 8; i++) { r.g[0][i] = 0; r.g[1][i] = constants[i]; } r.g[0][1] = group; r.arf[0x70][0] = sr(t.place); }
	void run(std::vector<Thread> &all)                      // all at once, in turns
	{
		std::vector<Thread *> live; for (Thread &t : all) live.push_back(&t);
		for (uint64_t n = 0; !live.empty() && !wrong; n++) {
			if (n > 20000000) return no("threads that never end");
			size_t k = 0;
			for (Thread *t : live) { bool goes = true; for (int i = 0; i < 16 && goes; i++) goes = step(*t); if (goes) live[k++] = t; }
			live.resize(k);
		}
	}
};
