// Is an old picture ever seen after the PC's sleep? The pretend Cezanne (cez_panel_test.cpp's fixture) as somebody in front of the panel sees it, looked at after
// every register write and every step of the clock: lamp on, pipe open, and a picture from before the sleep in the screen shown = red.
// Three stretches: until the driver is called (no code of it runs then; the 300 ms are assumed), its wake until the display is to be on, and from there without a
// new picture. The last two are red. argv: paint = this test makes the screens black before the sleep, as a driver that paints would
#define main panelMain
#include "cez_panel_test.cpp"
#undef main
static uint64_t last, span[3];
static int part;
static bool old()
{
	const struct cez_panel p = panel();
	if (!p.lit || !p.lamp) return false;
	for (uint32_t c : {77u, 1u}) {
		uint32_t same = 0;
		for (uint32_t y = 0; y < H; y += 100) same += *(uint32_t *)(mem.data() + p.offset + (uint64_t)y * p.stride) == dot(c, 0, y);
		if (same > 2) return true;
	}
	return false;
}
static void watch()
{
	static bool was;
	if (was) span[part] += ns - last;
	was = old();
	if (was && !span[part]) span[part] = 1;                  // seen, if only for a moment
	last = ns;
}
int main(int argc, char **argv)
{
	const bool paint = argc > 1 && !strcmp(argv[1], "paint");
	int red = 0;
	for (int k = 0; k < 16; k++) {
		const bool goes = k & 1, lit = k & 2, asleep = k & 4, firmware = !(k & 8);
		static char name[120];
		snprintf(name, sizeof name, "%s, %s, display %s before, firmware %s", goes ? "power goes (3)" : "power stays (2)", lit ? "full wake" : "background wake",
		         asleep ? "asleep" : "on", firmware ? "lights the panel" : "does nothing");
		if (goes && !firmware) continue;                 // the chip without a mode: amdWake gives up, cez_panel_test.cpp has it
		OK(up(name)); software(77); amdFlipServer(&h, true); OK(show(1)); live(300);
		if (asleep) { OK(amdPower(&h, false)); live(300); }
		if (goes) OK(amdSleep(&h, true)); else OK(amdRest(&h));
		if (paint) memset(mem.p + HOME, 0, (size_t)ROW * H), memset(mem.p + OFF, 0, (size_t)ROOM * 3);
		span[0] = span[1] = span[2] = 0; part = 0; last = ns; onStep = watch;
		if (firmware) cez_reset(chip, 1);
		onStep(); for (int i = 0; i < 300; i++) pass(1000);      // the kernel, until the framebuffer is asked
		part = lit ? 2 : 1;
		goes ? amdWake(&h, lit) : amdRise(&h, lit);
		live(1500);
		if (!lit) { part = 2; amdPower(&h, true); live(1500); }            // the key; WindowServer draws nothing yet
		const bool dark = !panel().lamp || !panel().lit;
		onStep = nullptr;
		amdFlipServer(&h, true); OK(show(9)); live(700); OK(seen(9) && panel().lamp);
		const bool seenOld = span[1] || span[2];
		printf("%-4s %-86s old picture, ms: %.1f before the driver, %.1f in the dark wake, %.1f after on; %s without a new picture\n", seenOld ? "RED" : "ok", name,
		       span[0] / 1e6, span[1] / 1e6, span[2] / 1e6, dark ? "dark" : "lit");
		red += seenOld;
		down();
	}
	printf("%d red, %d other faults\n", red, bad);
	return red || bad;
}
