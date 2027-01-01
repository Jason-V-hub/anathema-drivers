// SPDX-License-Identifier: MIT
// Offline fixture only. Dword indices into a modeled 1 MiB aperture.
// Test subtraction only after proving that it cannot wrap.
#pragma once
// The including test supplies bool and uint32_t with its target headers.

enum { XTX_C8_DIRECT_WORDS = 0x40000u };

static inline bool xtx_c8_direct(uint32_t base, uint32_t word)
{
	return base && base < XTX_C8_DIRECT_WORDS && word < XTX_C8_DIRECT_WORDS - base;
}
