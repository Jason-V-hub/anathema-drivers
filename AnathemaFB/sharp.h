// "Looks like" sizes for a dense panel: which panel is one, and the entry for its own size. No IOKit here (host tests).
#pragma once
#include "fbmode.h"

// pixels an inch across, from the first timing's millimetres, else the screen size in cm. 0: the EDID doesn't say
static inline uint32_t sharpPPI(const uint8_t *edid, uint32_t len, uint32_t w)
{
	if (!edid || len < 128) return 0;
	uint32_t mm = edid[54] || edid[55] ? edid[66] | (uint32_t)(edid[68] & 0xf0) << 4 : 0;
	// 16x9, 160x90 and the like are a shape, not a size
	if (mm < 170) mm = edid[21] >= 17 && edid[22] ? edid[21] * 10u : 0;
	return mm ? w * 254 / (mm * 10) : 0;
}

// A size drawn at twice the size is worth an entry where a Mac would have one: the panel has more pixels an inch than any Mac that
// drew one to one (133: MacBook Pro 15 inch 1680x1050), and what it looks like is no smaller than the smallest size Apple lists
// for a Retina Mac (1024x640, its tech specs). On other monitors it would only cost programs the 1:1 entry (hw_intel.cpp).
static inline bool sharpFits(uint32_t ppi, uint32_t w, uint32_t h) { return ppi > 133 && w >= 2048 && h >= 1280; }

// one picture, two entries: only what macOS makes of it differs
static inline bool sharpPair(const FBMode &a, const FBMode &b)
{
	return a.sharp != b.sharp && a.srcW == b.srcW && a.srcH == b.srcH && a.hActive == b.hActive && a.vActive == b.vActive &&
	       a.hBlank == b.hBlank && a.vBlank == b.vBlank && a.pclkKHz == b.pclkKHz;
}

// behind the n modes (the first is the panel's own): that one again, sharp. Not from 3840x2160 on, where macOS 27.3 makes its
// own (measured). Returns how many there are now
static inline uint32_t sharpTwin(FBMode *m, uint32_t n, uint32_t room, const uint8_t *edid, uint32_t len)
{
	if (!n || n >= room || m[0].sharp || m[0].srcW != m[0].hActive || m[0].srcH != m[0].vActive) return n;
	if (m[0].srcW >= 3840 && m[0].srcH >= 2160) return n;
	if (!sharpFits(sharpPPI(edid, len, m[0].srcW), m[0].srcW, m[0].srcH)) return n;
	m[n] = m[0];
	m[n].sharp = 1;
	m[n].preferred = 0;
	return n + 1;
}
