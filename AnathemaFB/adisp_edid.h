// SPDX-License-Identifier: MIT
#pragma once
// adisp_edid: the EDID of the screen the firmware's picture is on (DCN 2.1): over the AUX channel for DisplayPort and laptop panels, over the
// data lines (DDC) for HDMI and DVI. Nothing of the picture is touched. Portable like adisp.h.
#include "adisp.h"

enum { kADEdidMax = 512 };
enum ADEdidWhy { kADEdidOk = 0, kADEdidNoAnswer, kADEdidBroken, kADEdidOther, kADEdidBusy, kADEdidLate, kADEdidGone };

// what a channel came back with: the screen's own code (0 to 15), or why there is none
enum ADEdidReply { kADReplyAck = 0, kADReplyNack = 1, kADReplyDefer = 2, kADReplyI2cNack = 4, kADReplyI2cDefer = 8, kADReplyNone = 16, kADReplyGarbled = 17, kADReplyUnplugged = 18 };
enum ADEdidStep { kADStepNone = 0, kADStepSegment, kADStepOffset, kADStepRead };

// for the log: codes, lengths and counts, never a byte the screen sent (an EDID has a serial number in it)
struct ADEdidTalk {
	ADEdidStep step;          // the last message that failed; `at`: bytes read before it (segment, offset: 0 the address alone, 1 with the byte)
	ADEdidReply reply;
	uint16_t at, tries;
	uint16_t asked, defers, i2cDefers, longest, nacks, garbled, silent, empty, cut;       // `longest`: "later" in a row
	uint32_t bits;            // every status bit seen besides done and the length
};

struct ADEdid {
	ADEdidWhy why;
	uint32_t len;             // 0, or 128 for each block that came in whole
	int port;                 // the connector's transmitter the picture goes out by, -1: not found
	int line;                 // the channel that answered
	bool aux;
	uint32_t us;              // taken altogether
	ADEdidTalk talk;          // over AUX only
};

// d as adTakeOver left it. `room`: FB_MAX_MODES of them to work in, too much for the kernel's stack. `out` is only written when it returns kADEdidOk. Ends after 300 ms at the latest, whatever the chip does
ADEdidWhy adEdid(ADisp *d, uint64_t (*nowUs)(void *ctx), FBMode *room, uint8_t out[kADEdidMax], ADEdid *e);
