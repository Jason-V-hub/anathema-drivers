// After a wake the old desktop must not be seen before the lock window. lock_*_test.cpp show that for one driver each: AnathemaFB.cpp's own
// dropPicture, displayPower, hardwareSleep and hardwareWake (lock_watch.sh cuts them out) run with the real driver on its pretend chip, and the
// screen is looked at after every register write, every painted step and every look at the clock.
//
// Before this file: hw.h and the driver under test (LOCK_INTEL, LOCK_AMD, LOCK_VIRTIO, LOCK_BOCHS, LOCK_GEN12), and a clock:
//   static uint64_t lockNow();  static void lockPass(uint64_t ns);
// The time is the pretend clock's; only memory on the card costs any (lock.nsPerKB), by the byte.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint64_t lockNow();
static void lockPass(uint64_t ns);

static const uint32_t kOld = 0x00c0ffee, kNew = 0x00123456;       // no driver writes these by itself
static const uint64_t kLockPaintMax = 100000000;                  // ns "on" may paint

struct LockScreen {
	const char *name = "?";
	bool (*lit)() = nullptr;                   // somebody before the screen sees what the chip scans
	const uint32_t *(*scan)() = nullptr;       // ... which is this
	uint32_t stride = 0, rows = 0, width = 0;  // pixels
	const uint8_t *card = nullptr;             // the slow memory
	uint64_t cardLen = 0, nsPerKB = 0;
	// what was seen
	bool watch = false;
	const char *during = "";
	uint64_t looks = 0, litLooks = 0, seenOld = 0, paintNS = 0;
	int straight = 0;
	char first[260] = "";
};
static LockScreen lock;
static int lockBad;
#define LOCK_BAD(...) do { lockBad++; printf("LOCK %s: ", lock.name); printf(__VA_ARGS__); printf("\n"); } while (0)

static uint32_t lockRowsAt(const uint32_t *p, uint32_t colour)        // rows with it. The ends and the middle: pictures are filled by whole rows
{
	uint32_t n = 0;
	for (uint32_t y = 0; p && y < lock.rows; y++) {
		const uint32_t *r = p + (uint64_t)y * lock.stride;
		n += (r[0] & 0xffffff) == colour || (r[lock.width / 2] & 0xffffff) == colour || (r[lock.width - 1] & 0xffffff) == colour;
	}
	return n;
}

static uint32_t lockRows(uint32_t colour) { return lockRowsAt(lock.scan(), colour); }        // in what the chip scans

static void lockLook(const char *at)
{
	if (!lock.watch) return;
	lock.looks++;
	if (!lock.lit()) return;
	lock.litLooks++;
	const uint32_t n = lockRows(kOld);
	if (n && !lock.seenOld++) snprintf(lock.first, sizeof lock.first, "%u of %u old rows on a lit screen during \"%s\", seen at: %s", n, lock.rows, lock.during, at);
}

static void lockFill(volatile void *to, uint32_t colour)
{
	for (uint32_t y = 0; y < lock.rows; y++) for (uint32_t x = 0; x < lock.width; x++) ((volatile uint32_t *)to)[(uint64_t)y * lock.stride + x] = colour;
}

// the painter's memset: takes its time, and is looked at on the way
static void *lockSet(void *p, int v, size_t n)
{
	const bool card = (uint8_t *)p >= lock.card && (uint8_t *)p < lock.card + lock.cardLen;
	lockLook("before a painted step");
	(memset)(p, v, n);
	const uint64_t t = card ? n * lock.nsPerKB / 1024 : n / 10;      // 10 GB/s through a cache
	lock.paintNS += t;
	lockPass(t);
	lockLook("after a painted step");
	return p;
}
#define memset lockSet
#include "paint_limit.h"
#undef memset

// ---- as much of AnathemaFB as the four functions touch, and the drivers that aren't under test
#ifndef FB_LOG
#define FB_LOG(...) do { char lb[300]; snprintf(lb, sizeof lb, __VA_ARGS__); } while (0)
#endif
#ifndef LOCK_INTEL
bool intelPower(FBHW *, bool) { return true; }
bool intelWake(FBHW *, bool) { return true; }
bool intelFenceBack(FBHW *) { return true; }
bool intelSetsModes(FBHW *) { return false; }
bool intelSwitches(FBHW *) { return false; }
bool intelPanel(FBHW *) { return false; }
bool intelDark(FBHW *) { return false; }
void intelIrqEnable(FBHW *, bool) {}
void intelFlipHome(FBHW *, bool) {}
#endif
#ifndef LOCK_AMD
bool amdPower(FBHW *, bool) { return true; }
bool amdRest(FBHW *) { return true; }
bool amdRise(FBHW *, bool) { return true; }
bool amdSleep(FBHW *, bool) { return true; }
bool amdWake(FBHW *, bool) { return true; }
#endif
#ifndef LOCK_VIRTIO
void virtioPipeRelease(FBHW *) {}
void virtioSleep(FBHW *) {}
bool virtioWake(FBHW *) { return true; }
#endif
#ifndef LOCK_BOCHS
void bochsSleep(FBHW *) {}
bool bochsWake(FBHW *) { return true; }
#endif
void svgaSleep(FBHW *) {}
bool svgaWake(FBHW *) { return true; }

struct LockTimer { void setTimeoutMS(uint32_t) {} void cancelTimeout() {} };
struct LockColours { void setAwake(bool) {} void setLit(bool) {} };
static int panelLightAgain(void *) { return 0; }
static uint64_t uptimeNS() { lockLook("a look at the clock"); return lockNow(); }
static uint64_t uptimeMS() { return lockNow() / 1000000; }
struct AnathemaFB {
	FBHW hw = {};
	volatile unsigned char *fFrameBuffer = nullptr;
	bool poweredOff = false, oldPicture = false, darkWake = false, displayOn = false;
	uint64_t darkAt = 0, darkWakeAt = 0;
	uint32_t darkLooks = 0, darkLit = 0;
	void *light = nullptr;
	LockTimer *plugTimer = nullptr, *darkTimer = nullptr, *wakeLook = nullptr;
	LockColours *colours = nullptr;
	bool cardAnswers() { return true; }
	void monitorSeen(bool) {}
	void darkWakeOver(const char *) { darkWake = false; }
	void hardwareSleep();
	void hardwareWake(bool lit = true);
	void dropPicture(const char *when);
	void displayPower(bool on);
};
#include "lock_parts.inc"
static AnathemaFB fb;

// ---- the story: a desktop is up, the screen goes off, the key is pressed. `flip` (may be null) brings a picture through the display pipe
struct LockPath {
	void (*draw)(uint32_t colour);             // software's own screen
	bool (*flip)(uint32_t colour) = nullptr;   // false: not taken (while the screen is off)
	void (*home)() = nullptr;                  // the pipe is given back: software draws again
	void (*frames)() = nullptr;                // a few refreshes go by
	bool plain = false;                        // the output is never dark (a VM's window): a late frame is on show until "on" has painted
	void (*slept)() = nullptr;                 // what a system sleep does to the chip; null: no system sleep on this path
};

enum LockSleep { kLockDisplay, kLockSystem, kLockSystemDark, kLockStraightDark };      // straight: the PC sleeps without a display sleep before
static const char *const kLockSleeps[] = {"display sleep", "system sleep", "system sleep and a wake in the dark", "straight to system sleep and a wake in the dark"};

static void lockRound(const LockPath &p, LockSleep how, bool flipped, bool late, uint64_t *paint)
{
	char what[140];
	snprintf(what, sizeof what, "%s%s%s", kLockSleeps[how], flipped ? ", flipped screen" : "", late ? ", late frame" : "");
	lock.during = what;
	lock.watch = false;
	lock.seenOld = 0;
	if (!flipped && p.home) p.home();
	p.draw(kOld);
	if (flipped && !p.flip(kOld)) { LOCK_BAD("%s: the picture of before isn't taken", what); return; }
	if (p.frames) p.frames();
	if (!lock.lit() || lockRows(kOld) != lock.rows) { LOCK_BAD("%s: the desktop isn't shown before the sleep (%slit, %u of %u rows), nothing is tested", what, lock.lit() ? "" : "not ", lockRows(kOld), lock.rows); return; }
	// as AnathemaFB::setAttribute calls them
	if (how != kLockStraightDark) fb.displayPower(false);
	if (p.frames) p.frames();
	if (how != kLockDisplay) { fb.hardwareSleep(); p.slept(); }
	// gone when the screen goes off already, in software's screen and in what the chip has: whatever lights it behind our back doesn't show it
	if (const uint32_t n = lockRowsAt((const uint32_t *)fb.fFrameBuffer, kOld)) LOCK_BAD("%s: %u of %u old rows are in the memory after \"off\"", what, n, lock.rows);
	if (const uint32_t n = lockRows(kOld)) LOCK_BAD("%s: the chip has %u of %u old rows after \"off\"", what, n, lock.rows);
	if (lock.lit() && lockRows(0) != lock.rows) LOCK_BAD("%s: lit and not black after \"off\"", what);
	lock.watch = true;
	lockLook("off");
	if (how != kLockDisplay) {
		const uint64_t t0 = lock.paintNS;
		fb.hardwareWake(how == kLockSystem);
		*paint = lock.paintNS - t0;
		lockLook("the system is awake");
	}
	if (late) {
		if (p.plain) lock.watch = false;
		// drawn when the screen is off already: into the screen, and through the pipe if it takes one
		p.draw(kOld);
		if (flipped) p.flip(kOld);
		if (p.frames) p.frames();
		lockLook("a late frame");
	}
	if (how != kLockSystem) {
		const uint64_t t0 = lock.paintNS;
		fb.displayPower(true);
		*paint = lock.paintNS - t0;
	}
	if (p.plain && late && p.frames) p.frames();
	lock.watch = true;
	lockLook("on");
	if (p.frames) p.frames();
	lockLook("on, nothing new drawn yet");
	lock.watch = false;
	if (lock.seenOld && how == kLockStraightDark && late) {        // AnathemaFB.cpp's, the same for every driver: oldPicture is only set by a display sleep
		if (!lock.straight++) printf("%s: KNOWN GAP: %s\n", lock.name, lock.first);
	} else if (lock.seenOld) LOCK_BAD("%s", lock.first);
	p.draw(kNew);
	if (flipped && !p.flip(kNew)) LOCK_BAD("%s: no new frame is taken after the wake", what);
	if (p.frames) p.frames();
	if (!lock.lit()) LOCK_BAD("%s: the screen stays dark after the wake", what);
	else if (lockRows(kNew) != lock.rows) LOCK_BAD("%s: %u of %u rows of the new picture are shown", what, lockRows(kNew), lock.rows);
}

// What a driver is known not to keep (STATE, no cure yet). Said aloud each time, and a listed gap that is gone is an error too
enum LockGap { kLockNoGap, kLockGapSlow, kLockGapAlways };          // "on" paints more than 100 ms: never; with slow memory; at the speed measured on the chip already

// measured: how long the card's memory takes for 1 KB on the real chip; slow: on the slowest one seen
static const uint64_t kLockSlow = 160000;                           // ns: a Radeon laptop, 8100 KB in 1.3 s
static int lockRun(const LockPath &p, uint64_t measured, LockGap gap, bool straightGap = true)
{
	uint64_t worst[2] = {};
	for (int i = 0; i < 2; i++) {
		lock.nsPerKB = i ? kLockSlow : measured;
		for (int f = 0; f <= (p.flip ? 1 : 0); f++) for (int late = 0; late < 2; late++) for (int s = 0; s <= (p.slept ? 3 : 0); s++) {
			if (s == kLockSystem && late) continue;          // nobody draws while the PC sleeps
			uint64_t t = 0;
			lockRound(p, (LockSleep)s, f, late, &t);
			if (t > worst[i]) worst[i] = t;
		}
	}
	printf("%s: %llu looks, %llu of them at a lit screen; \"on\" paints %.1f ms as measured, %.1f ms with slow memory (pretend clock)\n", lock.name,
	       (unsigned long long)lock.looks, (unsigned long long)lock.litLooks, (double)worst[0] / 1e6, (double)worst[1] / 1e6);
	if (!lock.litLooks) LOCK_BAD("never looked at a lit screen");
	const LockGap is = worst[0] > kLockPaintMax ? kLockGapAlways : worst[1] > kLockPaintMax ? kLockGapSlow : kLockNoGap;
	if (is > gap) LOCK_BAD("\"on\" paints more than 100 ms%s", is == kLockGapSlow ? " when the memory is slow" : "");
	else if (is < gap) LOCK_BAD("a known gap (time to paint) is closed: take it off the list");
	else if (is) printf("%s: KNOWN GAP: \"on\" paints more than 100 ms%s\n", lock.name, is == kLockGapSlow ? " when the memory is slow" : "");
	if (p.slept && straightGap != (lock.straight != 0)) LOCK_BAD("a known gap (straight to sleep) is %s", lock.straight ? "open where it wasn't" : "closed: take it off the list");
	printf("%s: %s\n", lock.name, lockBad ? "FAILED" : "ok");
	return lockBad != 0;
}
