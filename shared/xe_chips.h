// The Intel Xe-LP graphics chips AnathemaXe drives: the one list for AnathemaXe, AnathemaAccel and AnathemaFB. The kexts' Info.plist name the
// same ids (AnathemaXe/test/chips_test.sh compares them). All of it only with boot-arg anametal.
//
// Why these two are the same to AnathemaXe and Mesa (public tables, MIT): Mesa's include/pci_ids/iris_pci_ids.h gives 0xa7a8 and 0xa7ad the same
// device description, rpl_p (src/intel/dev/intel_device_info.c, intel_device_info_rpl_p), so the same workarounds; what is fused off is read from
// the chip. They are not the same variant: a7a8 is a Raptor Lake-P, a7ad a Raptor Lake-U, so nothing is concluded about the display engine.
//   a7ad  Core 3 100U: compute, desktop and page flips ran on it
//   a7a8  Core i5-13420H (3 dual subslices, 48 EUs, 1400 MHz): the start tests of AnathemaXe passed. The desktop was reported
//         from an earlier state with another variant of AnathemaFB; this display part never ran on it, so it still asks for anxefb=1
//   the others (a720 a721 a7a0 a7a1 a7a9 a7aa a7ab a7ac): NOT TRIED WITH THIS CODE YET. Start with anxeself=7 (AnathemaXe/README.md)
#pragma once
#include <stdint.h>

// display: hw_gen12.cpp has run on it. twins: surface twins (xe_twin.h) were measured on it (anathema-drivers#109), so they are on by themselves;
// on the others only with boot-arg anxetwin=1
struct XeChip { uint16_t device; bool display, twins; };
static const XeChip kXeChips[] = {{0xa7ad, true, false}, {0xa7a8, false, true}, {0xa720, false, false}, {0xa721, false, false}, {0xa7a0, false, false},
	{0xa7a1, false, false}, {0xa7a9, false, false}, {0xa7aa, false, false}, {0xa7ab, false, false}, {0xa7ac, false, false}};

static inline const XeChip *xeChip(uint16_t vendor, uint16_t device)
{
	if (vendor == 0x8086) for (const XeChip &c : kXeChips) if (c.device == device) return &c;
	return nullptr;
}

// may our display part take the screen? Where it never ran only with boot-arg anxefb=1; else the firmware's picture stays, with IONDRV
static inline bool xeScreen(uint16_t vendor, uint16_t device, uint32_t anametal, uint32_t anxefb)
{
	const XeChip *c = xeChip(vendor, device);
	return c && anametal && (c->display || anxefb == 1);
}
