// SPDX-License-Identifier: MIT
#pragma once
// adisp_edid: the EDID of the screen the firmware's picture is on (DCN 2.1): over the AUX channel for DisplayPort and laptop panels, over the
// data lines (DDC) for HDMI and DVI. Nothing of the picture is touched. Portable like adisp.h.
#include "adisp.h"

enum { kADEdidMax = 512 };
enum ADEdidWhy { kADEdidOk = 0, kADEdidNoAnswer, kADEdidBroken, kADEdidOther, kADEdidBusy, kADEdidLate, kADEdidGone };

struct ADEdid {
	ADEdidWhy why;
	uint32_t len;             // 0, or 128 for each block that came in whole
	int port;                 // the connector's transmitter the picture goes out by, -1: not found
	int line;                 // the channel that answered
	bool aux;
};

// d as adTakeOver left it. `room`: FB_MAX_MODES of them to work in, too much for the kernel's stack. `out` is only written when it returns kADEdidOk. Ends after 300 ms at the latest, whatever the chip does
ADEdidWhy adEdid(ADisp *d, uint64_t (*nowUs)(void *ctx), FBMode *room, uint8_t out[kADEdidMax], ADEdid *e);
