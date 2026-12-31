// host test for probe_policy.h (display and 3D): clang++ -std=gnu++17 -Wall -Wextra -Werror test.cpp -o /tmp/t && /tmp/t
#include "probe_policy.h"
#include "refresh_pace.h"
#include <assert.h>
#include <stdio.h>

static void paceTest()
{
	// a picture that changes all the time, 4.4 ms for a whole 1920x1080 frame: with 33 ms of sleep after each it was
	// 26.7 pictures a second
	FBRefreshPace p = {};
	uint64_t at = 0;
	int looks = 0;
	for (; at < 1000000; looks++) at += 4400 + p.sleepUS(true, 4400);
	assert(looks >= 59 && looks <= 61);
	for (int i = 0; i < 29; i++) assert(p.sleepUS(false, 1000) == 15667);   // still for a moment only
	assert(p.sleepUS(false, 1000) == 32000);                               // half a second: 30 looks a second
	assert(p.sleepUS(true, 1000) == 15667);                                // and fast again at once
	assert(p.sleepUS(true, 12000) == 12000);                               // slow memory: at most half of the time
	assert(p.sleepUS(true, 40000) == 40000);

	// VirtIO rebuilds its timings with whole kHz clocks. A listed 720p24 can become 23999 mHz,
	// and 324x200 at 23 Hz can become 22988 mHz. Keep the measured period even when still.
	p.rate(23999); assert(1000 + p.sleepUS(true, 1000) == 41668);
	p.rate(23976); assert(1000 + p.sleepUS(true, 1000) == 41708);
	p.rate(22988); assert(1000 + p.sleepUS(true, 1000) == 43500);
	for (int i = 0; i < 30; i++) assert(1000 + p.sleepUS(false, 1000) == 43500);
	p.rate(20000); assert(1000 + p.sleepUS(true, 1000) == 50000);
	p.rate(19999); assert(1000 + p.sleepUS(true, 1000) == 16667);   // below the EDID floor
}

int main()
{
	paceTest();
	const uint16_t virtio[2] = {0x1af4, 0x1050};
	const uint16_t others[][2] = {{0x8086, 0x3e92}, {0x1234, 0x1111}, {0x10de, 0x2d04}, {0x1af4, 0x1041}};
	// virtio-gpu without the boot-arg: taken; anfb=0 (or any value without bit 0) turns it off
	assert(fbProbeWay(virtio[0], virtio[1], false, 0) == kFBWayDefault);
	assert(fbProbeWay(virtio[0], virtio[1], true, 0) == kFBWayOff);
	assert(fbProbeWay(virtio[0], virtio[1], true, 4) == kFBWayOff);
	assert(fbProbeWay(virtio[0], virtio[1], true, 5) == kFBWayArg);
	// a Radeon laptop's panel: only when somebody asks, and the installer's 5 is nobody asking
	assert(fbProbeWay(0x1002, 0x1638, false, 0) == kFBWayDefault && fbProbeWay(0x1002, 0x1638, true, 5) == kFBWayDefault && fbProbeWay(0x1002, 0x1638, true, 0) == kFBWayOff);
	assert(fbFlagsOf(kFBWayDefault, 0x1002, 0x1638, 5) == 1 && fbProbeWay(0x1002, 0x1637, false, 0) == kFBWayOptIn);
	assert(fbProbeWay(0x1002, 0x1638, true, 1) == kFBWayArg && fbProbeWay(0x1002, 0x1637, true, 5) == kFBWayArg);
	// VMware's card is a VM's too: taken, also with the anfb=5 every installation writes; its neighbours are not ours
	assert(fbProbeWay(0x15ad, 0x0405, false, 0) == kFBWayDefault && fbProbeWay(0x15ad, 0x0405, true, 0) == kFBWayOff);
	assert(fbProbeWay(0x15ad, 0x0405, true, 5) == kFBWayArg && fbFlagsOf(kFBWayDefault, 0x15ad, 0x0405, 0) == 1);
	assert(fbProbeWay(0x15ad, 0x0710, false, 0) == kFBWayOptIn && fbProbeWay(0x1af4, 0x0405, false, 0) == kFBWayOptIn);
	// real displays stay opt-in: nothing changes for them without anfb bit 0
	for (const auto &d : others) {
		assert(fbProbeWay(d[0], d[1], false, 0) == kFBWayOptIn);
		assert(fbProbeWay(d[0], d[1], true, 0) == kFBWayOptIn);
		assert(fbProbeWay(d[0], d[1], true, 2) == kFBWayOptIn);
		assert(fbProbeWay(d[0], d[1], true, 1) == kFBWayArg);
		assert(fbProbeWay(d[0], d[1], true, 5) == kFBWayArg);
	}
	// the Intel chip whose engine we drive by default; its relatives and other makers' devices of that number stay opt-in
	assert(fbProbeWay(0x8086, 0x0412, false, 0) == kFBWayDefault && fbProbeWay(0x8086, 0x0412, true, 0) == kFBWayOff);
	assert(fbProbeWay(0x8086, 0x0412, true, 33) == kFBWayArg);
	const uint16_t relatives[] = {0x0416, 0x041a, 0x0a16, 0x0d12, 0x0402};
	for (uint16_t d : relatives) assert(fbProbeWay(0x8086, d, false, 0) == kFBWayOptIn);
	assert(fbProbeWay(0x10de, 0x0412, false, 0) == kFBWayOptIn);
	// the HD 6000: taken by itself, with the flags it ran with in the MacBook Air; anbdw3d=0 (engine false) gives the display back, too
	assert(fbProbeWay(0x8086, 0x1626, false, 0) == kFBWayDefault && fbProbeWay(0x8086, 0x1626, true, 5) == kFBWayArg && fbProbeWay(0x8086, 0x1626, true, 0) == kFBWayOff);
	assert(fbFlagsOf(kFBWayDefault, 0x8086, 0x1626, 0) == 5 && fbFlagsOf(kFBWayArg, 0x8086, 0x1626, 5) == 5 && fbFlagsOf(kFBWayArg, 0x8086, 0x1626, 33) == 33);
	assert(fbBroadwellWay(0x8086, 0x1626, false, 0, true) == 2 && fbBroadwellWay(0x8086, 0x1626, false, 0, false) == 0);
	for (uint32_t arg = 0; arg < 5; arg++) for (int engine = 0; engine < 2; engine++)
		assert(fbBroadwellWay(0x8086, 0x1626, true, arg, engine) == (arg == 1 || arg == 2 ? arg : 0));
	// no other Broadwell (HD 5300 to Iris 6100) and no other maker's device of that number
	for (uint32_t d = 0; d < 0x10000; d++) {
		if (d != 0x1626) assert(!fbBroadwellWay(0x8086, (uint16_t)d, false, 0, true) && !fbBroadwellWay(0x8086, (uint16_t)d, true, 2, true));
		if (d >= 0x1600 && d < 0x1640 && d != 0x1626) assert(fbProbeWay(0x8086, (uint16_t)d, false, 0) == kFBWayOptIn);
	}
	assert(!fbBroadwellWay(0x1002, 0x1626, false, 0, true) && fbProbeWay(0x10de, 0x1626, false, 0) == kFBWayOptIn);
	assert(fbProbeTakes(kFBWayDefault) && fbProbeTakes(kFBWayArg));
	assert(!fbProbeTakes(kFBWayOff) && !fbProbeTakes(kFBWayOptIn));
	// virtio-gpu 3D: on where offered unless anvgpu3d=0; never where the device has no VIRGL
	assert(fb3DWay(false, 0, true) == kFB3DDefault);
	assert(fb3DWay(true, 1, true) == kFB3DArg);
	assert(fb3DWay(true, 0, true) == kFB3DOff);
	assert(fb3DWay(true, 0, false) == kFB3DOff);
	assert(fb3DWay(false, 0, false) == kFB3DNone);
	assert(fb3DWay(true, 1, false) == kFB3DNone);
	assert(fb3DOn(kFB3DDefault) && fb3DOn(kFB3DArg) && !fb3DOn(kFB3DOff) && !fb3DOn(kFB3DNone));
	// an installation's own anfb=5 leaves the HD 4600 its default; any other value, and any other device, gets what was asked for
	assert(fbFlagsOf(kFBWayDefault, 0x8086, 0x0412, 0) == 33 && fbFlagsOf(kFBWayArg, 0x8086, 0x0412, 5) == 33);
	assert(fbFlagsOf(kFBWayArg, 0x8086, 0x0412, 1) == 1 && fbFlagsOf(kFBWayArg, 0x8086, 0x0412, 49) == 49);
	assert(fbFlagsOf(kFBWayArg, 0x8086, 0x3e92, 5) == 5 && fbFlagsOf(kFBWayArg, 0x8086, 0x0416, 5) == 5);
	assert(fbFlagsOf(kFBWayDefault, 0x1af4, 0x1050, 0) == 1 && fbFlagsOf(kFBWayArg, 0x1af4, 0x1050, 5) == 5);
	// AnathemaXe's chips: only with anametal, all but a7ad only with anxefb=1 as well, and never another chip; an installation's anfb=5 is not asking
	assert(fbIsGen12(0x8086, 0xa7ad, 1, 0));
	assert(!fbIsGen12(0x8086, 0xa7ad, 0, 1));
	const uint16_t asked[] = {0xa7a8, 0xa720, 0xa721, 0xa7a0, 0xa7a1, 0xa7a9, 0xa7aa, 0xa7ab, 0xa7ac};
	for (uint16_t d : asked) assert(!fbIsGen12(0x8086, d, 1, 0) && !fbIsGen12(0x8086, d, 0, 1) && !fbIsGen12(0x8086, d, 1, 2) && fbIsGen12(0x8086, d, 1, 1));
	for (uint32_t d = 0; d < 0x10000; d++) {
		bool ours = d == 0xa7ad; for (uint16_t a : asked) ours |= d == a;
		if (!ours) assert(!fbIsGen12(0x8086, (uint16_t)d, 1, 1));
		assert(!fbIsGen12(0x10de, (uint16_t)d, 1, 1));
	}
	puts("probe policy: ok");
	return 0;
}
