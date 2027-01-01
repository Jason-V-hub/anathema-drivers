// SPDX-License-Identifier: MIT
// A dry run: hw_intel.cpp and idisp together, as the kext runs them, from the registers of a real machine. Needs no hardware.
//   bdw_dry look.txt fence.txt [flags of anfb] [us the panel stays silent after its power came]
// What the kext does around them (AnathemaFB.cpp) is copied here as calls in the same order.
#define IOSleep kitSleep
#define IODelay kitDelay
#define mach_absolute_time kitTime
#define IOLog kitLog
#include "stubs.h"
#undef IOSleep
#undef IODelay
#undef mach_absolute_time
#undef IOLog
#include <stdarg.h>
uint32_t dryRd(uint32_t a);
void dryWr(uint32_t a, uint32_t v);
void dryDelay(uint64_t us);
uint64_t dryNow();
void dryLoad(const char *look, const char *fence, uint32_t slow);
void dryPhase(const char *what);
void drySleep();
void dryPlug(int port, bool dp);
void dryUnplug(int port);
void dryState();
static void IOSleep(unsigned ms) { dryDelay(ms * 1000ull); }
static void IODelay(unsigned us) { dryDelay(us); }
static uint64_t mach_absolute_time() { return dryNow(); }
static void IOLog(const char *f, ...) { va_list a; va_start(a, f); printf("           | "); vprintf(f, a); va_end(a); }
#include "../shared/pci_back.h"
#include "hw.h"
#define rd32(h, o) dryRd(o)
#define wr32(h, o, v) dryWr(o, v)
#include "edid.cpp"
#include "hw_intel.cpp"
#include "panel_pwm.h"

bool fbMapBar(FBHW *, uint32_t, IOMemoryMap **, volatile uint8_t **va, IOPhysicalAddress *pa, uint64_t *len) { static uint8_t b; *va = &b; *pa = 0xC0000000; *len = 16u << 20; return true; }
void fbClearSurface(FBHW *, uint64_t) {}

int main(int argc, char **argv)
{
	if (argc < 3) { puts("bdw_dry look.txt fence.txt [anfb flags] [us]"); return 2; }
	const uint32_t flags = argc > 3 ? (uint32_t)atoi(argv[3]) : 1, slow = argc > 4 ? (uint32_t)atoi(argv[4]) : 0;
	const bool two = flags & kANFBModes;
	dryLoad(argv[1], argv[2], slow);
	FBHW h = {}, b = {};
	IOPCIDevice pci;
	pci.mem.pa = 0xB0000000;
	h.pci = &pci; h.kind = kFBIntelHSW; h.bdw = true; h.deviceID = 0x1626; h.flags = flags;
	dryPhase("probe");
	if (!intelProbe(&h)) { puts("not taken"); return 1; }
	dryPhase("start");
	if (two) dryPlug(1, true);
	if (!intelStart(&h)) { puts("not started"); return 1; }
	PanelPWM pwm;
	const char *why = pwm.take(intelPanelIO(&h), true, 0x9cc38086, true);
	printf("           light: %s, period %u, duty %u, level %u\n", why ? why : "taken", pwm.period, pwm.firmware, pwm.level);
	intelIrqEnable(&h, true);
	dryDelay(100000);
	const bool more = two && intelHeads(&h) > 1 && intelAttachHead(&b, &h, 1) && intelStart(&b);
	if (two) printf("           second output: %s\n", more ? "there" : "NONE");
	dryState();
	dryPhase("the first cursor");
	intelCursorState(&h, 700, 400, true);
	dryState();
	dryPhase("light 50, then 0, then 100");
	for (uint32_t l : {50u, 0u, 100u}) { pwm.level = l; if (!pwm.show(true)) puts("light: no"); }
	dryState();
	for (int i = 0; i < 2; i++) {
		dryPhase("display off (light out first, as macOS does)");
		pwm.show(false);
		printf("           off: %d\n", intelPower(&h, false));
		dryState();
		dryDelay(3000000);
		dryPhase("display on");
		printf("           on: %d\n", intelPower(&h, true));
		pwm.show(true);
		dryState();
	}
	dryPhase("sleep");
	intelIrqEnable(&h, false);
	if (more) intelPower(&b, false);
	printf("           off: %d\n", intelPower(&h, false));
	dryState();
	drySleep();
	dryPhase("wake");
	bool ok = intelWake(&h);
	printf("           wake: %d\n", ok);
	if (ok) intelIrqEnable(&h, true);
	if (more) printf("           second output's wake: %d\n", intelWake(&b));
	pwm.show(true);
	dryState();
	if (more) {
		dryPhase("the monitor is pulled");
		dryUnplug(1);
		int r = 0;
		if (IntelLook *look = intelLookBegin(&b, false, &r)) { intelLookAsk(&b, look); r = intelLookEnd(&b, look); }
		printf("           replug: %d\n", r);
		dryState();
		intelStop(&b); intelFree(&b);
	}
	dryPhase("the driver goes");
	pwm.giveBack();
	intelIrqEnable(&h, false);
	intelStop(&h);
	dryState();
	intelFree(&h);
}
