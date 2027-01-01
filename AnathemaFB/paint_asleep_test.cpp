// SPDX-License-Identifier: MIT
// Picture memory of any speed: what of the old picture is lit at a wake
#include <initializer_list>
#include <stdio.h>
#include <stdlib.h>
#include "paint_asleep.h"
static uint64_t clk, perStep; static int bad;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); bad = 1; } } while (0)
static uint64_t tick() { return clk += perStep / 2; }          // two looks at the clock a step: between them it is painted
static const uint64_t kB = 1280 * 800 * 4; static uint8_t *m;
static uint64_t lit() { uint64_t n = 0; for (uint64_t i = 0; i < kB; i++) n += m[i] != 0; return n; }
static uint64_t sleepFor(AsleepPaint &a, uint64_t ns)          // as the drivers do it
{
	const uint64_t t0 = clk; a.begin(kB, 5120, 2);
	while (a.more() && clk - t0 < ns) { a.step(m, tick); clk += 2000000; }
	return clk - t0;
}
int main()
{
	m = (uint8_t *)malloc(kB + 64); memset(m + kB, 5, 64);
	for (uint64_t ms : { 0, 20, 200 }) {
		perStep = ms * 1000000; AsleepPaint a;
		memset(m, 7, kB); sleepFor(a, 60000000000ull);
		CHECK(!lit() && a.all() && !a.more());
		const uint64_t t0 = clk; CHECK(!a.wake(m, [] { return clk; }, kClearNS, 0) && clk == t0 && !lit());     // nothing left to do
		// a frame drawn late: all of it, and one window of 24 x 24 pixels anywhere
		for (int k = 0; k < 200; k++) {
			a.begin(kB, 5120, 1); while (a.step(m, [] { return clk; })) { }
			const int x = (k * 631) % 1256, y = (k * 97) % 776;
			for (int r = 0; r < 24; r++) memset(m + (y + r) * 5120 + x * 4, 9, 96);
			CHECK(!a.wake(m, [] { return clk; }, kClearNS, 0)); CHECK(lit() < 24 * 96);
		}
		// woken early: what is left is told, and the time is kept
		memset(m, 7, kB); sleepFor(a, 3000000000ull); const uint64_t t1 = clk, left = a.wake(m, tick, kClearNS, 0);
		CHECK(lit() == left && clk - t1 <= kClearNS + 2 * perStep + 1); CHECK(ms == 200 ? left != 0 : !left);
		CHECK(!a.active() && !a.step(m, tick));
		memset(m, 7, kB); a.stop(); CHECK(!a.step(m, tick) && !a.wake(m, tick, kClearNS, 0) && lit() == kB);     // given up: not a byte
		for (int i = 0; i < 64; i++) CHECK(m[kB + i] == 5);
		// the way before this: one go of 2 s at the sleep and one at the wake
		memset(m, 7, kB); paintBlack(m, kB, tick); paintBlack(m, kB, tick); printf("%3d ms a step: %llu KB old before, 0 now\n", (int)ms, (unsigned long long)lit() >> 10);
	}
	puts(bad ? "paint_asleep_test: FAILED" : "paint_asleep_test: ok"); free(m); return bad;
}
