// SPDX-License-Identifier: MIT
#pragma once
#if defined(KERNEL) && defined(ANATHEMA_GRANITE)
#include <IOKit/pci/IOPCIDevice.h>

// One ASUS Granite Ridge board, either native or assigned to an Anthem guest.
static inline bool radeonGraniteBoard(IOPCIDevice *pci)
{
	return pci && pci->configRead32(0) == 0x13c01002 && pci->configRead32(8) == 0x030000c2 &&
	    pci->configRead32(0x2c) == 0x88771043;
}
#endif
