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
	memset(mem, 0, sizeof mem); c.clear(); c.clock = &us;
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
int main(int argc, char **)
{
	const bool verbose = argc > 1;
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
	// A screen's own ways, one at a time. Before 2027-01-01 the reader gave up on each of these whose line says "was: none"; a real laptop panel
	// was one of them: the last answer on its channel was the reply code alone, without an error
	struct Way { const char *name; std::function<void()> f; bool was; };
	const Way ways[] = {
		{"12 times later, by the channel", [] { c.onlyDefer = 0x20; c.defers = 12; }, true},
		{"12 times later, by the screen's I2C", [] { c.onlyDefer = 0x80; c.defers = 12; }, true},
		{"28 times later, both in turn", [] { c.defers = 28; }, false},
		{"its I2C at 100 kHz", [] { c.i2cUs = 90; }, false},
		{"its I2C at 10 kHz", [] { c.i2cUs = 900; }, false},
		{"its I2C at 10 kHz, 7 bytes at most", [] { c.i2cUs = 900; c.atMost = 7; }, false},
		{"3 empty answers before each read", [] { c.empties = 3; }, false},
		{"8 empty answers before each read", [] { c.empties = 8; }, false},
		{"a write with nothing through so far", [] { c.wroteSoFar = true; }, false},
		{"the address alone first", [] { c.wantsStart = true; }, false},
		{"the chip's too-short bit", [] { c.chipBits = true; }, false},
		{"the index moves with every read", [] { c.moves = true; }, false},
		{"no, then yes", [] { c.nacks = 1; }, true},
		{"5 times no, then yes", [] { c.nacks = 5; }, false},
		{"says no for 80 ms after power", [] { c.nackUntil = us + 80000; }, false},
		{"silent for 120 ms after power", [] { c.deafUntil = us + 120000; }, false},
		{"unplugged for 50 ms after power", [] { c.unpluggedUntil = us + 50000; }, false},
		{"slow in everything", [] { c.i2cUs = 300; c.wantsStart = c.chipBits = c.wroteSoFar = c.moves = true; c.atMost = 15; c.empties = 2; c.deafUntil = us + 20000; }, false},
	};
	for (const Way &y : ways) for (uint32_t blocks = 1; blocks < 3; blocks++) {
		const ADEdidWhy w = go([&] { c.screen(0, 2560, 1600, blocks); y.f(); });
		const uint32_t want = 128 * blocks;
		// at 10 kHz the second block may not get through in time; the first alone is good
		const bool good = !w && (is(0, want) || (c.i2cUs > 100 && is(0, 128)));
		CHECK(good);
		if (blocks == 1 && (verbose || !good)) printf("%-40s %s  why %d, %3u ms, last status %08x%s\n", y.name, good ? "EDID" : "none", w, (uint32_t)(took / 1000), c.R(0x1f54), y.was ? "" : "  (was: none)");
	}
	for (uint32_t k = 1; k < 16; k++) CHECK(!go([&] { c.atMost = k; }) && is(0, 256));
	// a screen that never says more than "yes": ended in time, and the log says where
	CHECK(go([] { c.empties = 0xffffffff; c.emptyLeft = c.empties; }) != kADEdidOk && c.startsAt[0] > 20);
#ifndef OLD_READER
	CHECK(e.talk.step == kADStepRead && e.talk.reply == kADReplyAck && e.talk.at == 0 && e.talk.empty >= 32);
	CHECK(go([] { c.nack = true; }) == kADEdidNoAnswer && e.talk.step == kADStepOffset && e.talk.reply == kADReplyI2cNack && e.talk.at == 0 && e.talk.nacks && took > 140000 && took < 200000);
	CHECK(go([] { c.defer = true; c.onlyDefer = 0x20; }) != kADEdidOk && e.talk.reply == kADReplyDefer && e.talk.longest == 32 && !e.talk.i2cDefers && e.talk.tries == 32);
	CHECK(go([] { c.defer = true; c.onlyDefer = 0x80; }) != kADEdidOk && e.talk.reply == kADReplyI2cDefer && !e.talk.defers);
	CHECK(go([] { c.dumb = true; }) == kADEdidNoAnswer && e.talk.reply == kADReplyNone && e.talk.silent && took < 200000);
	CHECK(go([] { c.garbled = true; }) == kADEdidNoAnswer && e.talk.reply == kADReplyGarbled && e.talk.bits == 0x4000);
	CHECK(go([] { c.extra = 3; }) == kADEdidNoAnswer && e.talk.reply == kADReplyGarbled && !e.talk.bits && !e.talk.cut);
	CHECK(go([] { c.stuck = true; }) != kADEdidOk && took < 200000);
	// so slow that the time is over in the middle: the last request is still waited for
	CHECK(go([] { c.takesUs = 300; c.i2cUs = 1500; c.atMost = 1; }) == kADEdidLate && took > 290000);
	CHECK(!go([] { c.takesUs = 300; }) && is(0, 256) && took < 30000);
	CHECK(go([] { c.unpluggedUntil = ~0ull; }) == kADEdidNoAnswer && e.talk.reply == kADReplyUnplugged);
	CHECK(!go([] { c.atMost = 7; }) && e.talk.step == kADStepNone && e.talk.cut == 2 && e.us && e.us <= took);       // the next ones are asked for 7
	CHECK(!go() && !e.talk.longest && !e.talk.bits && e.talk.asked == 4 + 8 + 4 + 8 - 0u - 2u);
#endif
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
