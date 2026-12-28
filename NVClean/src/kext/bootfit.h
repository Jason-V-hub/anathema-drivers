// SPDX-License-Identifier: MIT
#pragma once
#include <stdint.h>

// Only accept the entire pitched boot surface, including padding on the last row.
static inline bool nvcBootFits(uint64_t bar, uint64_t bytes, uint64_t base,
                              uint32_t width, uint32_t height, uint32_t pitch, uint32_t depth)
{
    if (!bar || !bytes || bytes > UINT64_MAX - bar || base < bar) return false;
    const uint64_t offset = base - bar;
    if (offset >= bytes || depth != 32 || !width || !height || width > pitch / 4) return false;
    return height <= (bytes - offset) / pitch;
}
