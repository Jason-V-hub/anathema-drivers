// SPDX-License-Identifier: MIT
// Host test of adisp_edid.cpp on made-up screens: what they send gets through whole, and nothing broken ever does.
#include <stdio.h>
#include <functional>
#include "adisp_edid.h"
// as much of IOKit as hw.h names
class IOPCIDevice; class IOMemoryMap; class IOBufferMemoryDescriptor; class IOMemoryDescriptor; class OSObject; struct IOLock;
typedef uint64_t IOPhysicalAddress; typedef int IOReturn;
#include "edid.cpp"
#include "edid_chip.h"
static uint32_t mem[0x8000];
static EdidChip c;
static uint64_t us;
static int bad;
#define CHECK(x) do { if (!(x)) { bad++; printf("line %d: %s\n", __LINE__, #x); } } while (0)
static uint32_t rd(void *, uint32_t r) { us++; return c.read(r); }
static void wr(void *, uint32_t r, uint32_t v) { us++; c.write(r, v); }
static uint32_t slowly = 1;                // a sleep takes so many times what was asked for
static void wait(void *, uint32_t n) { us += n * slowly; }
static uint64_t now(void *) { return c.deadClock ? 5 : us; }
static ADisp d;
static uint8_t out[512];
static ADEdid e;
static FBMode room[FB_MAX_MODES];
static uint64_t took;
static uint32_t before[0x8000];
static ADEdidWhy go(const std::function<void()> &f = [] {})
{
	memset(mem, 0, sizeof mem); c.clear();
	d = {}; d.io = {nullptr, rd, wr, wait}; d.base = EdidChip::SEG; d.taken = true; d.pipe = 0; d.mode.hActive = 2560; d.mode.vActive = 1600;
	c.light(0, 0, 0, 0); c.screen(0, 2560, 1600, 2);
	f();
	memset(out, 0x5a, sizeof out); memcpy(before, mem, sizeof mem);
	const uint64_t t = us;
	const ADEdidWhy w = adEdid(&d, now, room, out, &e);
	took = us - t;
	CHECK(w == e.why && took < 330000 && c.badWrites == 0);
	if (w) { CHECK(!e.len && e.line == -1); for (uint8_t b : out) CHECK(b == 0x5a); }
	if (!c.dieAt) for (int l = 0; l < 5; l++) {             // pads and channels as the firmware left them, nothing held
		CHECK(c.R(0x28d0 + 4 * l) == before[c.SEG + 0x28d0 + 4 * l] && (c.R(0x1f50 + 0x1c * l) & 1) == (before[c.SEG + 0x1f50 + 0x1c * l] & 1));
		CHECK((c.R(0x1f52 + 0x1c * l) & 0xc) != 4 && (c.R(0x1e99) & 0xc) != 4);
		CHECK(!c.open[l]);
	}
	CHECK(c.dieAt || (c.R(0x291d) == before[c.SEG + 0x291d] && c.R(0x28ff) == before[c.SEG + 0x28ff]));
	return w;
}
static bool is(int l, uint32_t n) { return e.len == n && e.line == l && !memcmp(out, c.edid[l], n); }
int main()
{
	c.regs = mem; c.size = 0x8000;
	// laptop panels and DisplayPort
	CHECK(go() == kADEdidOk && is(0, 256) && e.port == 0 && e.aux && took < 60000);
	CHECK(!go([] { c.screen(0, 2560, 1600, 1); }) && is(0, 128));
	CHECK(!go([] { c.screen(0, 2560, 1600, 4); }) && is(0, 512));
	CHECK(!go([] { c.screen(0, 2560, 1600, 4); c.edid[0][126] = 9; c.fix(c.edid[0]); }) && is(0, 512));       // more blocks than there is room for
	CHECK(!go([] { c.screen(0, 2560, 1600, 4); c.edid[0][126] = 9; c.fix(c.edid[0]); c.endless = true; }) && is(0, 512));
	CHECK(!go([] { c.atMost = 7; }) && is(0, 256));
	CHECK(!go([] { c.atMost = 1; c.screen(0, 2560, 1600, 1); }) && is(0, 128));
	CHECK(!go([] { c.defers = 5; }) && is(0, 256));
	CHECK(!go([] { c.R(0x1f50) = 0; }) && is(0, 256));                                     // the channel is off: on, and off again
	CHECK(!go([] { c.deadClock = true; }) && is(0, 256));
	// another transmitter, another front end, another pipe; a second screen on the same laptop is not ours
	CHECK(!go([] { memset(mem, 0, sizeof mem); d.pipe = 2; c.has[0] = 0; c.light(0, 1, 0, 0); c.light(3, 2, 2, 0); c.screen(3, 2560, 1600, 2); }) && is(3, 256) && e.port == 3);
	CHECK(!go([] { c.pad(1); c.screen(1, 2560, 1600, 1); }) && is(0, 256));
	// wired otherwise: the only other one that fits, never one of two, never one of another size
	CHECK(!go([] { c.has[0] = 0; c.pad(2); c.screen(2, 2560, 1600, 1); }) && is(2, 128) && e.port == 0);
	CHECK(go([] { c.has[0] = 0; c.pad(2); c.screen(2, 2560, 1600, 1); c.pad(3); c.screen(3, 2560, 1600, 1); }) == kADEdidOther);
	CHECK(go([] { c.has[0] = 0; c.pad(2); c.screen(2, 1920, 1080, 1); }) != kADEdidOk);
	CHECK(go([] { c.screen(0, 1920, 1200, 2); }) == kADEdidOther);
	CHECK(go([] { c.R(0x20b0) = 0; }) != kADEdidOk && !c.writes);                          // nobody knows where the picture goes
	// broken ones
	CHECK(go([] { c.edid[0][20] ^= 1; }) == kADEdidBroken);
	CHECK(go([] { c.edid[0][1] = 0; c.fix(c.edid[0]); }) == kADEdidBroken);
	CHECK(go([] { memset(c.edid[0], 0, 512); }) == kADEdidBroken);
	CHECK(go([] { memset(c.edid[0], 0xff, 512); }) == kADEdidBroken);
	CHECK(go([] { c.has[0] = 64; }) == kADEdidBroken);
	CHECK(!go([] { c.edid[0][200] ^= 1; }) && is(0, 128));                                 // the second block: the first one is as good as before
	CHECK(!go([] { memcpy(c.edid[0] + 128, c.edid[0], 128); }) && is(0, 128));             // the first one sent again
	CHECK(!go([] { memset(c.edid[0] + 128, 0, 128); }) && is(0, 128));
	// no answers
	CHECK(go([] { c.has[0] = 0; }) == kADEdidNoAnswer);
	CHECK(go([] { c.nack = true; }) == kADEdidNoAnswer);
	CHECK(go([] { c.garbled = true; }) == kADEdidNoAnswer);
	for (int k = 0; k < 2; k++) {
		CHECK(go([&] { c.defer = true; c.deadClock = k; }) != kADEdidOk);
		CHECK(go([&] { c.stuck = true; c.deadClock = k; }) != kADEdidOk);
		CHECK(go([&] { c.fwOwns = true; c.deadClock = k; for (int l = 0; l < 5; l++) { c.pad(l); c.R(0x1f52 + 0x1c * l) = 8; } }) != kADEdidOk && !c.starts);
	}
	auto allHang = [] { c.stuck = true; for (int l = 0; l < 5; l++) { c.pad(l); c.screen(l, 2560, 1600, 1); } };
	CHECK(go([&] { allHang(); c.deadClock = true; }) == kADEdidLate);                      // the waits alone end it
	slowly = 4; CHECK(go(allHang) == kADEdidLate); slowly = 1;                             // and the clock alone
	CHECK(go([] { c.has[0] = 0; c.pad(2); c.R(0x28d8) = 0x1010; c.screen(2, 2560, 1600, 1); }) == kADEdidNoAnswer && !c.startsAt[2]);      // an HDMI socket's line isn't asked this way
	CHECK(go([] { d.dead = true; }) == kADEdidGone && !c.asked);
	CHECK(go([] { d.taken = false; }) == kADEdidGone && !c.asked);
	// HDMI and DVI
	for (int mode = 2; mode < 4; mode++) for (int l = 0; l < 5; l++) {
		auto lit = [&] { memset(mem, 0, sizeof mem); c.has[0] = 0; c.light(l, 1, 0, mode); c.screen(l, 2560, 1600, 4); c.R(0x28ff) = 0x3fffff; };
		CHECK(!go(lit) && is(l, 512) && !e.aux);
		CHECK(go([&] { lit(); c.edid[l][30] ^= 4; }) == kADEdidBroken);
		CHECK(go([&] { lit(); c.nack = true; }) == kADEdidNoAnswer);
		CHECK(go([&] { lit(); c.stuck = true; }) != kADEdidOk);
		CHECK(go([&] { lit(); c.R(0x1e99) = 8; }) != kADEdidOk && !c.starts);
	}
	// the card goes at any moment: no write after it was noticed, no half an EDID
	for (int hdmi = 0; hdmi < 2; hdmi++) for (uint32_t k = 1, done = 0; !done && k < 20000; k++) {
		const ADEdidWhy w = go([&] { if (hdmi) { memset(mem, 0, sizeof mem); c.light(0, 0, 0, 3); } c.dieAt = k; });
		done = c.asked < k;
		CHECK(w == kADEdidOk ? !c.told && is(0, 256) : !done && w == kADEdidGone);      // it may go unseen after the last look
		if (bad > 20) break;
	}
	printf(bad ? "adisp_edid: FAILED\n" : "adisp_edid: ok\n");
	return bad != 0;
}
