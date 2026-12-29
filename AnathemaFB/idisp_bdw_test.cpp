// SPDX-License-Identifier: MIT
// host test of idisp on a made-up Broadwell (HD 6000) whose panel the firmware lit. It is strict: Haswell's interrupt
// registers, the clock select the panel's transcoder doesn't have, and any write while only looking are failures.
//   c++ -std=gnu++17 idisp_bdw_test.cpp idisp.cpp idisp_edid.cpp idisp_gen9.cpp; idisp_bdw_mutants.sh plants faults
#include "idisp.h"
#include <map>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(c, ...) do { if (!(c)) { printf("FAILED %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); puts(""); exit(1); } } while (0)

namespace {
struct Chip {
	std::map<uint32_t, uint32_t> r;
	uint32_t second[3] = {};               // IIR keeps one more event behind the one it shows
	int writes = 0, foul = 0;
	uint32_t foulAt = 0, loseWrite = 0;    // this register loses its next write that isn't 0
	bool gone = false;
	uint32_t get(uint32_t a) { auto i = r.find(a); return i == r.end() ? 0 : i->second; }
	void check(uint32_t a)
	{
		// DEISR..DEIER and ERR_INT are Haswell's; 0x4614C would be the eDP transcoder's clock select
		if ((a >= 0x44000 && a <= 0x4400C) || a == 0x44040 || a == 0x4614C) { foul++; foulAt = a; }
		// transcoders A to C and pipes B and C have no power unless the well is on
		if (!gone && !(r[0x45404] >> 30 & 1) && ((a >= 0x60400 && a < 0x60500) || a == 0x70008 || (a >= 0x61000 && a < 0x63000) || (a >= 0x71000 && a < 0x73000))) { foul++; foulAt = a; }
	}
	uint32_t master()
	{
		uint32_t m = get(0x44200) & 1u << 31;
		for (int p = 0; p < 3; p++) if (get(0x44408 + 0x10 * p) & get(0x4440C + 0x10 * p)) m |= 1u << (16 + p);
		return m;
	}
	bool irq() { const uint32_t m = master(); return m >> 31 && m << 1; }
	void event(int p, uint32_t bit)
	{
		bit &= ~get(0x44404 + 0x10 * p);
		if (get(0x44408 + 0x10 * p) & bit) second[p] |= bit;
		r[0x44408 + 0x10 * p] = get(0x44408 + 0x10 * p) | bit;
	}
	uint32_t rd(uint32_t a)
	{
		check(a);
		if (gone) return ~0u;
		return a == 0x44200 ? master() : get(a);
	}
	void wr(uint32_t a, uint32_t v)
	{
		check(a);
		writes++;
		if (gone) return;
		if (a == loseWrite && v) { loseWrite = 0; return; }
		for (int p = 0; p < 3; p++) if (a == 0x44408u + 0x10 * p) { r[a] = (get(a) & ~v) | (second[p] & v); second[p] &= ~v; return; }
		r[a] = v;
	}
};

uint32_t crd(void *c, uint32_t a) { return ((Chip *)c)->rd(a); }
void cwr(void *c, uint32_t a, uint32_t v) { ((Chip *)c)->wr(a, v); }
void nodelay(void *, uint32_t) {}
void quiet(void *, const char *, ...) {}

// 1440x900 at 60 Hz (88.75 MHz) on pipe A, port A, 2 lanes of 2.7 GHz, 6 bit colour: numbers made up in the shape the public registers have
void panel(Chip *c)
{
	auto &r = c->r;
	r[0x130040] = 1u << 30 | 1u << 26;                                         // 540 MHz
	r[0x145D10] = 0x05a2404f; r[0x145D14] = 0x140000a0;
	r[0x45404] = 0;
	r[0x46100] = 1u << 29;                                                     // port A: LCPLL 1350
	for (int p = 1; p < 5; p++) r[0x46100 + 4 * p] = 7u << 29;
	r[0x6F000] = 1599u << 16 | 1439; r[0x6F004] = 1599u << 16 | 1439; r[0x6F008] = 1519u << 16 | 1487;
	r[0x6F00C] = 925u << 16 | 899; r[0x6F010] = 925u << 16 | 899; r[0x6F014] = 908u << 16 | 902;
	r[0x6F400] = 0x82120002; r[0x7F008] = 0xC0000000;
	r[0x6001C] = 1439u << 16 | 899;
	r[0x70180] = 0x98000000; r[0x70188] = 5760;
	r[0x64000] = 0x80000002; r[0x64040] = 0x80000300;
	for (int p = 0; p < 3; p++) r[0x44404 + 0x10 * p] = ~0u;
}

void open(IDisp *d, Chip *c)
{
	*d = IDisp{};
	d->io = IDIO{c, crd, cwr, nodelay, quiet};
	d->gen = kIDHaswell;
	d->bdw = true;
}

void clocks()
{
	static const struct { uint32_t bits, fuse, kHz; } t[] = {
		{0, 0, 450000}, {1u << 26, 0, 540000}, {2u << 26, 0, 337500}, {3u << 26, 0, 675000}, {3u << 26, 1u << 24, 450000},
		{1u << 26 | 1u << 21, 0, 0},                                           // on the FCLK: not ours to use
	};
	for (auto &e : t) {
		Chip c;
		IDisp d;
		panel(&c);
		c.r[0x130040] = 1u << 30 | e.bits;
		c.r[0x42014] = e.fuse;
		open(&d, &c);
		const bool found = idProbe(&d);
		CHECK(found == (e.kHz != 0), "LCPLL %08x", c.r[0x130040]);
		if (e.kHz) CHECK(d.cdclkKHz == e.kHz, "%u for %u", d.cdclkKHz, e.kHz);
	}
}

void handsOff()
{
	Chip c;
	IDisp d;
	panel(&c);
	open(&d, &c);
	CHECK(idProbe(&d), "the panel isn't found");
	CHECK(d.trans == 3 && d.pipe == 0 && d.ddi == 0 && d.fwMode.hActive == 1440 && d.fwMode.vActive == 900, "trans %d pipe %d %ux%u", d.trans, d.pipe, d.fwMode.hActive, d.fwMode.vActive);
	CHECK(!idCanSetModes(&d) && !idColdStart(&d) && idSetPower(&d, false) && idSetPower(&d, true) && !idFwOnly(&d, nullptr), "it would change something");
	// a monitor beside it isn't ours yet either
	d.trans = 0; d.ddi = 1; d.link = kIDDP; d.fw.clkSel = 0;
	CHECK(!idCanSetModes(&d), "no tables for its ports yet");
	CHECK(!c.writes, "%d writes while looking", c.writes);
	CHECK(!c.foul, "touched %05x", c.foulAt);
}

void interrupts()
{
	Chip c;
	IDisp d;
	panel(&c);
	open(&d, &c);
	CHECK(idProbe(&d), "no panel");
	idIrqEnable(&d, true, false);
	c.event(0, 1);
	c.event(1, 1);                                                             // another pipe's: not asked for
	CHECK(c.irq() && idIrq(&d, 1) == kIDEvVblank && !c.irq(), "vblank");
	c.event(0, 1); c.event(0, 1);
	CHECK(idIrq(&d, 2) == kIDEvVblank && c.irq() && idIrq(&d, 3) == kIDEvVblank && !c.irq(), "the second event behind the first");
	c.event(0, 1u << 31);
	CHECK(!c.irq(), "an underrun has no interrupt of its own");
	c.event(0, 1);
	CHECK(idIrq(&d, 4) == kIDEvVblank && d.dry == 1, "underruns %u", d.dry);
	CHECK(!idIrqCheck(&d), "nothing is wrong");
	c.r[0x4440C] = 0;                                                          // the enable is lost
	CHECK(idIrqCheck(&d), "not noticed");
	c.event(0, 1);
	CHECK(c.irq() && idIrq(&d, 5) == kIDEvVblank, "not back");
	c.loseWrite = 0x4440C;
	idIrqEnable(&d, true, false);
	CHECK(idIrqCheck(&d), "a lost write isn't noticed");
	idIrqDisable(&d);
	c.event(0, 1);
	CHECK(!c.irq() && !(c.get(0x44200) >> 31), "still on");
	// a cause that never clears ends with the interrupt off
	idIrqEnable(&d, true, false);
	uint32_t ev = 0;
	int n = 0;
	for (; n < 20000 && !(ev & kIDEvStorm); n++) { c.event(0, 1); ev = idIrq(&d, 10); }
	CHECK(ev & kIDEvStorm && !c.irq(), "a storm of %d", n);
	CHECK(!c.foul, "touched %05x", c.foulAt);
}

void gone()
{
	Chip c;
	IDisp d;
	panel(&c);
	open(&d, &c);
	CHECK(idProbe(&d), "no panel");
	idIrqEnable(&d, true, false);
	c.gone = true;
	for (int i = 0; i < 10; i++) CHECK(!idIrq(&d, (uint64_t)i), "an event from no chip");
	CHECK(!idIrqCheck(&d) && !d.dry, "a look at no chip");
	IDisp e;
	open(&e, &c);
	CHECK(!idProbe(&e), "found a panel on no chip");
	CHECK(!c.foul, "touched %05x", c.foulAt);
}
}

int main()
{
	clocks();
	handsOff();
	interrupts();
	gone();
	puts("idisp broadwell: ok");
}
