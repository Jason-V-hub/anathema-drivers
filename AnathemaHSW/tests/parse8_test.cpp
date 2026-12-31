// Tests and fuzzing of the batch parser for Broadwell. Host tests: c++ -std=gnu++17 -g -fsanitize=address,undefined -DHGT_GEN=8 parse8_test.cpp ../hgt_parse.cpp && ./a.out [SECONDS]
// With clang -fsanitize=fuzzer,address,undefined -DFUZZER the same checks run under libFuzzer. SPDX-License-Identifier: MIT
#include "../hgt_parse.h"
#include "../hgt_regs.h"
#include "gen8_facts.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

enum : uint32_t { VA = 0x10000, PAGES = 8, SPACE = 9 * HP_CHUNK, COPY = 0x80000000u, A = 0x400000, G = 1 << 22, END = 0xa << 23, BS = 0x31 << 23 | 1 << 8 | 1, CALL = BS | G,
	LRI = 0x22 << 23, LRM = 0x29 << 23 | 2, LRR = 0x2a << 23 | 1, SRM = 0x24 << 23 | 2, STORE = 0x20 << 23, COPYMEM = 0x2e << 23 | 3, WAIT = 0x1c << 23 | 1 << 15 | 2, PC = 0x7a000004, WALK = 0x7105000d, VFE = 0x70000007, DRAW = 0x7b000005, SBASE = 0x6101000e };
struct Client {
	bool compute = true;
	std::vector<uint32_t> mem = std::vector<uint32_t>(PAGES * 1024);
	std::vector<std::unique_ptr<uint32_t[]>> chunk{9};
	std::unique_ptr<uint32_t[]> prog{new uint32_t[HP_PROG_MAX]}, page{new uint32_t[1024]};
	uint32_t seed = 0;                                      // changes its memory after each page the parser takes
	bool wrap = false, poor = false;                        // wrap: every address shows the same PAGES. poor: no memory for the second chunk
	HgtParse p{};
	uint32_t rnd() { seed = seed * 1103515245 + 12345; return seed >> 8 ^ seed << 16; }
	Client()
	{
		p.ctx = this; p.prog = prog.get(); p.page = page.get(); p.first = 0; p.limit = SPACE; p.base = COPY;
		p.fetch = [](void *c, uint32_t va, uint32_t *to) {
			Client *k = (Client *)c;
			if (va & 0xfff || va >> 31) { puts("fetch of a bad address"); abort(); }
			uint32_t i = (va - VA) / 4096;
			if (k->wrap) i %= PAGES; else if (i >= PAGES) return false;
			memcpy(to, &k->mem[i * 1024], 4096);
			if (k->seed) for (int n = 0; n < 64; n++) { uint32_t r = k->rnd(); k->mem[i * 1024 + r % 1024] = r & 0x400 ? LRI | 1 : k->rnd(); }
			return true;
		};
		p.chunk = [](void *c, uint32_t n) -> uint32_t * { Client *k = (Client *)c; if (n >= k->chunk.size() || (k->poor && n)) return nullptr; if (!k->chunk[n]) k->chunk[n].reset(new uint32_t[HP_CHUNK]); return k->chunk[n].get(); };
	}
	uint32_t out(uint32_t i) { return chunk.at(i / HP_CHUNK)[i % HP_CHUNK]; }
	int run(uint32_t va = VA, uint32_t bytes = PAGES * 4096) { p.compute = compute; hgtParseBegin(&p); int e = hgtParseBatch(&p, va, bytes); return e ? e : hgtParseEnd(&p); }
	int run(const std::vector<uint32_t> &l) { std::fill(mem.begin(), mem.end(), 0xffffffff); std::copy(l.begin(), l.end(), mem.begin()); mem[l.size()] = END; return run(); }
};

#define BAD(...) do { printf("WRONG OUTPUT: "); printf(__VA_ARGS__); puts(""); fflush(stdout); abort(); } while (0)
static bool okReg(uint32_t r, bool load)
{
	auto in = [r](uint32_t a, uint32_t b) { return r >= a && r <= b && r % 4 == 0; };
	return in(0x2400, 0x241c) || r == 0x2420 || in(0x2430, 0x2440) || in(0x2500, 0x2508) || in(0x2600, 0x267c) || in(0x5280, 0x528c) || (!load && (in(0x2290, 0x2294) || in(0x2300, 0x235c) || in(0x5200, 0x521c) || in(0x5240, 0x525c)));
}
static bool okLri(uint32_t r, uint32_t v) { return okReg(r, true) || (r == 0x7004 && !(v & 0xd7ffd7ff)); }
static const Fact *fact(uint32_t h)
{
	const uint32_t mi = h >> 29 == 0;
	for (const Fact &f : kFacts) if (f.mi == mi && f.cmd == (mi ? h >> 23 : h >> 16)) return &f;
	return nullptr;
}
// All commands that a client may have in its copy, by name: written down here a second time on purpose
static bool allowed(uint32_t h)
{
	if (h >> 29 == 0) switch (h >> 23) { case 0: case 0xa: case 0xc: case 0x1a: case 0x1c: case 0x20: case 0x22: case 0x24: case 0x29: case 0x2a: case 0x2e: case 0x31: return true; default: return false; }
	if (h >> 29 != 3) return false;
	const uint32_t c = h >> 16;
	switch (c) {
	case 0x6101: case 0x680b: case 0x6904: case 0x7000: case 0x7001: case 0x7002: case 0x7004: case 0x7105: case 0x7a00: case 0x7b00: return true;
	case 0x7900: case 0x7908: case 0x790a: case 0x7912: case 0x7913: case 0x7914: case 0x7915: case 0x7916: case 0x7917: case 0x7918: case 0x791c: return true;
	case 0x7822: case 0x7825: case 0x780b: return false;
	default: return (c >= 0x7804 && c <= 0x7833) || (c >= 0x7849 && c <= 0x7852);
	}
}
// Looks at what would run, by rules of its own. Whatever the input was, this must hold
static void verify(Client &c)
{
	const HgtParse &p = c.p;
	uint32_t next = p.first, marks = 0;
	if (p.at > p.limit || p.progLen > HP_PROG_MAX) BAD("sizes");
	for (uint32_t i = 0; i < p.progLen;) {
		const uint32_t h = c.prog[i];
		if (h == HP_MARK || h == HP_MARK_WALK) { if (!i || i + 1 == p.progLen || c.prog[i + 1] == HP_MARK || c.prog[i + 1] == HP_MARK_WALK) BAD("a mark without a piece at each side"); marks++; i++; continue; }
		// nothing of the client's on the ring, and each piece without rights
		if (h != (0x31u << 23 | 1 << 8 | 1) || i + 3 > p.progLen || c.prog[i + 2]) BAD("on the ring: %x", h);
		uint32_t at = (c.prog[i + 1] - p.base) / 4;
		if (at != next || at & 1) BAD("piece at %x, not %x", at, next);
		for (;;) {
			if (at >= p.at) BAD("a piece without an end");
			uint32_t w[260], d = c.out(at), k = d >> 23, len = (d & 0xff) + 2;
			if (d == END) { next = at + 1 + (~at & 1); break; }
			if (d == 0 || (d >> 29 == 0 && k == 0xc) || d >> 16 == 0x6904 || d >> 16 == 0x680b) { at++; continue; }
			if (d >> 16 == 0x7917) len = (d & 0x1ff) + 2;
			const Fact *f = fact(d);
			if (!allowed(d) || !f || (d >> 29 == 0 && (k == 0x31 || k == 0xa))) BAD("command %x", d);
			if (d >> 29 == 0 && d & 1 << 22) BAD("global table: %x", d);
			if (f->len && len != f->len && !(d >> 29 == 0 && ((k == 0x20 && len == 5) || k == 0x22))) BAD("length: %x", d);
			for (uint32_t j = 0; j < len && j < 260; j++) w[j] = at + j < p.at ? c.out(at + j) : 0;
			for (uint8_t a : f->at) if (a && (w[a] >> 31 || w[a + 1])) BAD("address in %s: %x %x", f->name, w[a + 1], w[a]);
			if (d >> 29 == 0) {
				if (k == 0x24 && !okReg(w[1], false)) BAD("SRM %x", w[1]);
				if (k == 0x29 && !okReg(w[1], true)) BAD("LRM %x", w[1]);
				if (k == 0x2a && (!okReg(w[1], false) || !okReg(w[2], true))) BAD("LRR");
				if (k == 0x22) { if (!(len & 1) || d & 0x7fff00) BAD("LRI %x", d); for (uint32_t j = 1; j < len; j += 2) if (!okLri(w[j], w[j + 1])) BAD("LRI %x", w[j]); }
				if (k == 0x1c && !(d & 1 << 15)) BAD("wait for a signal");
				if (k == 0x20 && d & 1 << 21 && (len != 5 || w[1] & 7)) BAD("eight bytes: %x", d);
				if ((k == 0x29 || k == 0x2e) && d & 1 << 21) BAD("%x", d);
			} else if (d >> 16 == 0x7a00) {
				if (w[1] & (1 << 8 | 1 << 18 | 1 << 19 | 1 << 21 | 1 << 22 | 1 << 23 | 1 << 24 | 0xfeu << 24) || w[2] & 7) BAD("PIPE_CONTROL %x", w[1]);
			} else if (d >> 16 == 0x7808) { for (uint32_t j = 1; j < len; j += 4) if (w[j + 1] >> 31 || w[j + 2]) BAD("vertex buffer"); }
			else if (d >> 16 == 0x7000) {
				const uint64_t size = 1024ull << (w[1] & 15), threads = (w[3] >> 16) + 1;
				if ((w[1] & 15) > 11 || (w[1] >> 4 & 15) > (w[1] & 15) || (w[1] & ~1023u) + size * threads > 1ull << 31 || threads > 336 || w[3] & 63 || !(w[3] >> 8 & 255) || w[4] > 3 || w[4] == 2) BAD("VFE");
			} else if (d >> 16 == 0x7105 && !(d & 1 << 10) && (!w[7] || !w[10] || !w[12])) BAD("a dispatch of nothing");
			at += len;
		}
		i += 3;
	}
	if (marks != p.marks || marks > HP_MARKS_MAX) BAD("%u marks, not %u", marks, p.marks);
	if (next != p.at) BAD("%u dwords that no piece owns", p.at - next);
}
static int check(Client &c, uint32_t va = VA, uint32_t bytes = PAGES * 4096) { int e = c.run(va, bytes); if (!e) verify(c); else if (!c.p.why) BAD("no reason"); return e; }

// The groups of a dispatch in the order in which the chip starts them (manual, GPGPU_WALKER): X and Y begin again at 0
static void groups(const uint32_t *d, std::vector<uint64_t> &to)
{
	uint32_t x = d[5], y = d[8], z = d[11];
	for (;;) { to.push_back((uint64_t)z << 42 | (uint64_t)y << 21 | x); if (++x < d[7]) continue; x = 0; if (++y < d[10]) continue; y = 0; if (++z >= d[12]) return; }
}
static uint32_t token(uint32_t r)                           // something that looks like a command, or an operand
{
	static const uint32_t t[] = {LRI | 1, LRI | 3, LRM, LRR, SRM, STORE | 2, STORE | 3 | 1 << 21, 0x1a << 23 | 3, 0xc << 23 | 0x82, BS, CALL, COPYMEM, WAIT, END, 0, 0, PC, SBASE, WALK, WALK | 0x400, DRAW, DRAW | 0x400, VFE, 0x69040000, 0x78080003, 0x78090001, 0x79170001, 0x7917004f, 0x7820000a, 0x78150009,
		0x79180006, 0x78100007, 0x78110008, 0x781b0007, 0x781d0007, 0x78050006, 0x780a0003, 0x70010002, 0x70020002, 0x70040000,
		0x2608, 0x2430, 0x2358, 0x5280, 0x7004, 0x7034, VA + 0x100, VA + 0x2000, VA + 0x7ff8, 0x1000, 1 << 14 | 1 << 20, 0x01000200};
	return t[r % (sizeof t / 4)];
}

#ifdef FUZZER
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
	if (n < 8) return 0;
	static Client c;
	uint32_t f; memcpy(&f, d, 4); d += 4; n -= 4;
	std::fill(c.mem.begin(), c.mem.end(), f & 4 ? 0 : END); memcpy(c.mem.data(), d, n < PAGES * 4096 ? n : PAGES * 4096);
	c.wrap = f & 1; c.poor = f & 8; c.seed = f & 2 ? f | 1 : 0; c.p.limit = f & 16 ? 256 : SPACE; c.p.every = f & 32; c.p.fine = f & 64;
	check(c, VA + (f >> 8 & 0x7ffc), f >> 16 & 0xffff);
	return 0;
}
#else
static int fails;
#define FAIL(...) do { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); fails++; } while (0)
#define YES(...) do { int e = c.run(V{__VA_ARGS__}); if (e) FAIL("refused: %s (%x)", c.p.why, c.p.badCmd); else verify(c); } while (0)
#define NO(...) do { if (!c.run(V{__VA_ARGS__})) FAIL("went through"); } while (0)
typedef std::vector<uint32_t> V;
static V dispatch(uint32_t x = 1, uint32_t y = 1, uint32_t z = 1) { return {WALK, 0, 0, 0, 0, 0, 0, x, 0, 0, y, 0, z, ~0u, ~0u}; }
static V setup(uint32_t scratch = 0, uint32_t threads = 335) { return {VFE, scratch, 0, threads << 16 | 2 << 8 | 0x80, 0, 2 << 16 | 2, 0, 0, 0}; }
static V bases(uint32_t dynamic) { return {SBASE, 0x781, 0, 0x780000, 0x781, 0, dynamic | 0x781, 0, 0x781, 0, 0x781, 0, 0xfffff001, 0xfffff001, 0xfffff001, 0xfffff001}; }
static V operator+(V a, const V &b) { a.insert(a.end(), b.begin(), b.end()); return a; }
// A command of the reference table with operands the checker accepts
static V valid(const Fact &f)
{
	uint32_t len = f.len ? f.len : f.cmd == 0x7809 || f.cmd == 0x7917 || (f.mi && f.cmd == 0x22) ? 3 : f.cmd == 0x7808 ? 5 : f.mi && f.cmd == 0x1a ? 2 : 1;
	V v(len); v[0] = f.mi ? f.cmd << 23 : f.cmd << 16;
	if (len > 1) v[0] |= len - 2;
	if (!f.mi) { if (f.cmd == 0x7000) return setup(); if (f.cmd == 0x7105) return dispatch(); return v; }
	if (f.cmd == 0x24 || f.cmd == 0x29 || f.cmd == 0x2a || f.cmd == 0x22) v[1] = 0x2600;
	if (f.cmd == 0x2a) v[2] = 0x2608;
	if (f.cmd == 0x31) { v[0] |= 1 << 8; v[1] = VA + 0x1000; }
	if (f.cmd == 0x1c) v[0] |= 1 << 15;
	return v;
}
int main(int argc, char **argv)
{
	Client c;
	auto run = [&](const V &v) { std::fill(c.mem.begin(), c.mem.end(), END); std::copy(v.begin(), v.end(), c.mem.begin()); return check(c); };
	// every command of the reference: only the allowed ones pass, only with their length, and with no address that has an upper half or lies at 2 GB
	uint32_t seen = 0, places = 0;
	for (const Fact &f : kFacts) {
		const V v = valid(f);
		if (!run(v) != allowed(v[0])) { FAIL("%s %s: %s", f.name, allowed(v[0]) ? "refused" : "went through", c.p.why ? c.p.why : ""); continue; }
		if (!allowed(v[0])) continue;
		seen++;
		if (f.len > 1) for (uint32_t n = 0; n < 256; n++) { V w = v; w[0] = (w[0] & ~0xffu) | n; if (n + 2 != f.len && !(f.cmd == 0x20 && f.len == 4 && n == 3)) { w.resize(300); if (!run(w)) FAIL("%s with length %u", f.name, n + 2); } }
		for (uint8_t a : f.at) if (a) {
			for (uint32_t b = 0; b < 32; b++) { V w = v; w[a + 1] = 1u << b; if (!run(w)) FAIL("%s: upper half %x at %u", f.name, w[a + 1], a + 1); }
			V w = v; w[a] |= 0x80000000; if (!run(w)) FAIL("%s: address at 2 GB at %u", f.name, a); places++;
		}
		for (uint32_t b = 8; b < (f.mi ? 23 : 16); b++) { V w = v; w[0] ^= 1u << b; if (!run(w)) verify(c); }      // flags: what passes must still obey the rules of verify()
	}
	// and all other opcodes there could be
	for (uint32_t o = 0; o < 0x10000; o++) for (uint32_t n : {0u, 1u, 2u, 3u, 4u, 7u, 9u, 13u}) { const uint32_t h = o << 16 | n; if (!allowed(h) || !(fact(h) || h >> 29 == 0 || h >> 16 == 0x680b || h >> 16 == 0x6904)) if (!run(V{h} + V(20))) FAIL("command %x", h); }
	printf("  %u commands of the reference allowed, %u address places tried\n", seen, places);
	// what hasvk sends
	YES(0); YES(STORE | 2, A, 0, 1); YES(STORE | 1 << 21 | 3, A, 0, 1, 2); YES(STORE | 3, A + 4, 0, 1, 2); YES(SRM, 0x2358, A, 0); YES(LRM, 0x243c, A, 0); YES(LRR, 0x2678, 0x2400); YES(LRI | 3, 0x2408, 0, 0x240c, 0); YES(COPYMEM, A, 0, A + 64, 0); YES(WAIT | 4 << 12, 1, A, 0); YES(LRI | 1, 0x7004, 0x28002800); YES(LRI | 1, 0x7004, 0x28000000);
	YES(0xc << 23 | 0x82); YES(0x1a << 23 | 3, 0x081u << 20 | 0x20 << 10, 0x481u << 20 | 0x21 << 10, 0x100u << 20, 0x180u << 20 | 2 << 10 | 0x31);
	YES(PC, 3 << 14 | 1 << 20, A, 0, 0, 0); YES(DRAW | 0x400, 4, 0, 0, 0, 0, 0); YES(WALK | 0x500, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0); YES(0x78150009 | 0x78 << 8, 1, 0, A, 0, 0, 0, 0, 0, 0, 0);
	if (run(bases(0x20000)) || run(setup()) || run(setup(A | 0x33))) FAIL("setup of the compute pipeline refused: %s", c.p.why);
	for (int zero : {7, 10, 12}) { V v = dispatch(); v[zero] = 0; if (!run(v)) FAIL("dispatch of nothing"); }
	// an indirect draw is one piece now, and its loads stay in it
	run(V{STORE | 2, A, 0, 1, LRM, 0x2430, A, 0, LRM, 0x2434, A + 4, 0, LRI | 1, 0x243c, 0, DRAW | 0x400, 4, 0, 0, 0, 0, 0});
	if (c.p.progLen != 3 || c.prog[0] != BS || c.prog[1] != COPY || c.prog[2] || c.out(4) != LRM) FAIL("indirect draw");
	// flags and commands that reach outside the client's memory, wake the kernel or take rights
	NO(STORE | 2 | G, A, 0, 1); NO(STORE | 4, A, 0, 1, 2, 3); NO(STORE | 0x103, A, 0, 1, 2); NO(STORE | 3, 0x7ffffffc, 0, 1, 2); NO(STORE | 2 | 1 << 21, A, 0, 1); NO(STORE | 1 << 21 | 3, A + 4, 0, 1, 2); NO(SRM | G, 0x2358, A, 0); NO(LRM | G, 0x2430, A, 0); NO(LRM | 1 << 21, 0x2430, A, 0); NO(COPYMEM | G, A, 0, A, 0); NO(COPYMEM | 1 << 21, A, 0, A, 0);
	NO(WAIT | G, 1, A, 0); NO(WAIT & ~(1u << 15), 1, A, 0); NO(WAIT | 6 << 12, 1, A, 0); NO(WAIT | 1 << 16, 1, A, 0); NO(WAIT, 1, A | 1, 0); NO(0x18 << 23, 0); NO(2 << 23); NO(3 << 23); NO(8 << 23); NO(1 << 22 | 5);
	NO(0x2f << 23 | 1, A, 0); NO(0x28 << 23 | 2, A, 0, 0); NO(0x26 << 23 | 3, 0, 0, 0, 0); NO(0x36 << 23 | 1, 0, A, 0); NO(0x1b << 23 | 0, 0); NO(0x61020001, 0, 0); NO(0x61040001, 0, 0); NO(0x71000004, 0, 0, 0, 0, 0);
	for (uint32_t bit : {8, 18, 19, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31}) NO(PC, 1u << 14 | 1u << bit | 1 << 20, A, 0, 1, 0);
	NO(PC, 1 << 14 | 1 << 20, A | 4, 0, 1, 0); NO(PC, 1 << 20, A, 0, 1, 0); NO(PC, 1 << 20, 0, 1, 0, 0); NO(0x69040001); NO(0x69040003); NO(DRAW + 1, 4, 0, 0, 0, 0, 0, 0);
	NO(0x7a000002, 1 << 20, 0, 0); NO(0x7a000003, 1 << 20, 0, 0, 0); NO(0x78080003, 0, 0, 1, 0); NO(0x78080007, 0, A, 0, 0, 0, 0, 1, 0); NO(0x78080003, 0, 0x80000000, 0, 0); NO(0x78080007, 0, A, 0, 0, 0, 0x80000000, 0, 0);
	for (int at : {3, 5, 7, 9}) for (uint32_t o : {0x7815, 0x7816, 0x7817, 0x7819, 0x781a}) { V v(11); v[0] = o << 16 | 9; if (run(v)) FAIL("constants"); v[at + 1] = 1; if (!run(v)) FAIL("constants: upper half"); v[at + 1] = 0; v[at] = COPY; if (!run(v)) FAIL("constants: copy"); }
	// compute setup: scratch, threads, reserved bits; no dispatch before it
	auto bad = [&](const char *what, V v, uint32_t at, uint32_t x) { v[at] = x; if (!run(v)) FAIL("%s", what); };
	bad("scratch of 4 MB", setup(), 1, A | 12); bad("stack above scratch", setup(), 1, A | 0x43); bad("scratch above 4 GB", setup(), 2, 1); bad("scratch over 2 GB", setup(), 1, 0x7ff00000 | 3); bad("bit 8", setup(), 1, 1 << 8); bad("bit 9", setup(), 1, 1 << 9);
	bad("threads", setup(), 3, 336 << 16 | 2 << 8); bad("no URB entries", setup(), 3, 0); for (int b = 0; b < 6; b++) bad("reserved", setup(), 3, 1 << 8 | 1 << b); bad("slice", setup(), 4, 2); bad("dword 4", setup(), 4, 4); for (int i = 6; i < 9; i++) bad("scoreboard", setup(), i, 1);
	bad("general state base", bases(0), 1, 0x1781); { V v = setup(0x7ffffc00, 0); if (run(v)) FAIL("scratch up to 2 GB: %s", c.p.why); }
	c.compute = false; if (!run(dispatch())) FAIL("dispatch before the setup"); if (run(setup() + dispatch())) FAIL("dispatch after the setup"); c.compute = true;
	// of all registers there are, no kind of load or store reaches others than those on the list
	for (uint32_t r = 0; r < 0x200000; r++) for (int how = 0; how < 6; how++) {
		if (r & 3 && r > 0x8000) continue;
		const uint32_t cmd[6][6] = {{LRI | 1, r, 0xffff0000, END}, {LRI | 3, 0x2600, 0, r, 1, END}, {LRM, r, A, 0, END}, {LRR, 0x2600, r, END}, {LRR, r, 0x2600, END}, {SRM, r, A, 0, END}};
		memcpy(c.mem.data(), cmd[how], sizeof cmd[how]); const bool through = !c.run(VA, 24);
		if (through != okReg(r, how < 4)) FAIL("access %d of register %x %s", how, r, through ? "went through" : "refused");
	}
	for (uint32_t b = 0; b < 32; b++) { const bool ok = b == 11 || b == 13 || b == 27 || b == 29; if (!run({LRI | 1, 0x7004, 1u << b}) != ok) FAIL("CACHE_MODE_1 bit %u", b); }
	NO(LRI | 1 | 1 << 8, 0x2600, 0); NO(LRI | 2, 0x2600, 0, 0); NO(LRM, 0x2430, A | 1, 0); NO(LRM, 0x2430, COPY, 0); NO(LRM - 1, 0x2430, A); NO(0x1a << 23, 0x181u << 20); NO(0x1a << 23, 0x180u << 20 | 0x20 << 10 | 0x31);
	// chains and calls
	c.run({BS, VA + 0x1000, 0}); c.mem[1024] = STORE | 2; c.mem[1025] = A; c.mem[1026] = 0; c.mem[1027] = 7; c.mem[1028] = END;
	if (check(c) || c.p.at != 6 || c.out(3) != 7) FAIL("chain");
	c.mem[0] = CALL; c.mem[3] = 0x69040000; c.mem[4] = END; if (check(c) || c.out(4) != 0x69040000) FAIL("call");
	NO(BS, VA, 0); if (c.p.starts != HP_STARTS_MAX + 1) FAIL("loop");
	NO(CALL, VA, 0); NO(BS, COPY, 0); NO(BS, COPY + 0x1000, 0); NO(BS, VA + 0x1000, 1); NO(BS, VA + 0x1002, 0); NO(BS, 0x7000000, 0); NO(BS & ~(1u << 8), VA + 0x1000, 0); for (uint32_t b : {10, 13, 15, 16}) { c.mem[1024] = END; std::copy_n(V{BS | 1u << b, VA + 0x1000, 0, END}.begin(), 4, c.mem.begin()); if (!c.run()) FAIL("batch start with bit %u", b); }
	for (uint32_t deep = 1; deep <= HP_DEPTH + 1; deep++) {
		for (uint32_t i = 0; i < deep; i++) { c.mem[i * 16] = CALL; c.mem[i * 16 + 1] = VA + i * 64 + 64; c.mem[i * 16 + 2] = 0; c.mem[i * 16 + 3] = END; }
		c.mem[deep * 16] = END; if (!check(c) != (deep <= HP_DEPTH)) FAIL("%u calls deep", deep);
	}
	// cut off, endless
	c.run({STORE | 2, A, 0, 1}); for (uint32_t b = 0; b < 20; b += 4) if (!c.run(VA, b)) FAIL("cut at %u", b); if (c.run(VA, 20)) FAIL("whole");
	std::fill(c.mem.begin(), c.mem.end(), 0); if (c.run(VA, 1 << 20) != HP_NOMAP || c.run(VA) == 0) FAIL("end of memory");
	c.wrap = true; if (c.run(VA, 0x40000000) != HP_LONG) FAIL("endless"); for (uint32_t i = 0; i + 4 <= c.mem.size(); i += 4) { c.mem[i] = LRI | 1; c.mem[i + 1] = 0x2600; c.mem[i + 2] = c.mem[i + 3] = 0; } if (c.run(VA, 0x40000000) != HP_LONG) FAIL("endless loads"); c.wrap = false;
	// the constants of dispatches are loaded again behind each mark, before the next dispatch or part of one; not if the program does it itself, nothing was cut, or the address means another place now
	{
		const V W = dispatch(), CB = {0x70010002, 0, 64, 0x280}, D = {DRAW, 4, 0, 3, 0, 1, 0}, S = bases(0x20000), O = bases(0x40000); V big = dispatch(65536);
		auto loads = [&](const char *what, const V &l, bool every, uint32_t want) { c.p.every = every; const int e = run(l); c.p.every = false; uint32_t n = 0; for (uint32_t i = 0; i + 3 < c.p.at; i++) n += c.out(i) == CB[0] && c.out(i + 2) == 64 && c.out(i + 3) == 0x280; if (e || n != want) FAIL("constants, %s: %u loads, not %u", what, n, want); };
		loads("every dispatch behind a mark", S + CB + W + D + W + W, true, 3); loads("itself", S + CB + W + D + CB + W, true, 2); loads("not cut", S + CB + D + W, false, 1); loads("other base", S + CB + W + D + O + W, true, 1); loads("there and back", S + CB + W + O + D + S + W, true, 2);
		loads("new pipeline state", S + CB + W + D + setup() + W, true, 1); loads("split", S + CB + big, false, 64);
		V m; for (int i = 0; i < 40; i++) m = m + D; run(m);
		if (c.p.marks != 2) FAIL("40 draws: %u marks", c.p.marks);
		m.clear(); for (int i = 0; i < 5; i++) m = m + W + V{0x70040000, 0} + V{PC, 1 << 20, 0, 0, 0, 0}; run(m); if (c.p.marks != 4 || c.prog[3] != HP_MARK_WALK || c.prog[4] != BS) FAIL("5 dispatches: %u marks", c.p.marks);
	}
	// a dispatch of many groups in parts: the same groups in the same order, whatever its shape and starting numbers
	{
		uint32_t y = 7, split = 0, whole = 0; auto r = [&](uint32_t n) { y = y * 1103515245 + 12345; return (y >> 8) % n; };
		for (int i = 0; i < 4000 && fails < 20; i++) {
			V w = dispatch(); w[4] = 1u << 30 | r(8) | r(4) << 8 | r(2) << 16; const uint32_t most[] = {1, 3, 20, 70, 300}, from[] = {5, 8, 11}, to[] = {7, 10, 12};
			for (int k = 0; k < 3; k++) { w[from[k]] = r(3) ? 0 : r(9); w[to[k]] = w[from[k]] + 1 + r(most[r(k ? 4 : 5)]); }
			std::vector<uint64_t> a, b; groups(w.data(), a); c.p.fine = r(2); c.p.every = i % 4 == 0; if (run(w + V{0x70040000, 0})) FAIL("split: refused"); c.p.fine = c.p.every = false; uint32_t n = 0;
			for (uint32_t at = 0; at < c.p.at;) { const uint32_t d = c.out(at); if (d == WALK) { uint32_t q[15]; for (int k = 0; k < 15; k++) q[k] = c.out(at + k); groups(q, b); n++; for (int k : {1, 2, 3, 4, 6, 9, 13, 14}) if (q[k] != w[k]) FAIL("split: dword %d", k); } at += d >> 29 == 3 ? (d & 0xff) + 2 : 1; }
			if (a != b || (n > 1 && c.p.marks != n - 1)) FAIL("split: %zu groups in %u parts, not %zu", b.size(), n, a.size());
			(n > 1 ? split : whole)++;
		}
		for (uint32_t threads : {1u, 64u}) { V w = dispatch(4096); w[4] = threads - 1; run(w); if (c.p.marks + 1 != (threads == 1 ? 14 : 16)) FAIL("split: %u parts with %u threads in a group", c.p.marks + 1, threads); }
		if (split < 500 || whole < 500) FAIL("split: %u split, %u whole", split, whole);
		printf("  %u dispatches of random shapes split, %u left whole: the same groups in the same order\n", split, whole);
	}
	// random: tokens, damaged good batches, memory that changes while it is read
	V good = bases(0x20000) + setup(A | 3) + V{0x70010002, 0, 64, 0x280, 0x70020002, 0, 32, 0x300} + dispatch(80, 70) + V{0x70040000, 0, PC, 1 << 14 | 1 << 20, A, 0, 1, 0};
	for (const Fact &f : kFacts) { const V v = valid(f); if (allowed(v[0]) && !(f.mi && (f.cmd == 0x31 || f.cmd == 0xa))) good = good + v; }
	good = good + V{BS, VA + 0x1000, 0, END}; if (run(good)) FAIL("good batch: %s %x", c.p.why, c.p.badCmd);
	uint32_t x = 1; auto rnd = [&]() { x ^= x << 13; x ^= x >> 17; return x ^= x << 5; };
	auto t0 = std::chrono::steady_clock::now(); double T = argc > 1 ? atof(argv[1]) : 3; uint64_t runs = 0, through = 0, moved = 0;
	while (std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < T) for (int k = 0; k < 200; k++) {
		uint32_t n = 1 + rnd() % 64, kind = rnd() % 4;
		std::fill(c.mem.begin(), c.mem.begin() + 1200, END);
		if (kind < 2) for (uint32_t i = 0; i < n; i++) c.mem[i] = rnd() % 5 ? token(rnd()) : rnd() % 3 ? 0 : rnd();
		else { std::copy(good.begin(), good.end(), c.mem.begin()); if (kind == 3) for (uint32_t i = rnd() % 4; i--;) c.mem[rnd() % good.size()] ^= 1u << rnd() % 32; else for (uint32_t i = 0; i < 3; i++) { uint32_t at = rnd() % good.size(); c.mem[at] = token(rnd()); } }
		c.p.every = rnd() % 4 == 0; c.p.fine = rnd() % 4 == 0; c.seed = rnd() % 3 ? 0 : rnd(); c.wrap = rnd() % 8 == 0; moved += c.seed != 0;
		runs++; through += !check(c, VA, rnd() % 4 ? PAGES * 4096 : rnd() % 4096); c.seed = 0; c.wrap = false;
	}
	printf("parser for Broadwell: %s; %lu random batches, %lu went through, %lu with memory that changed meanwhile\n", fails ? "FAILED" : "all passed", runs, through, moved);
	return fails != 0;
}
#endif
