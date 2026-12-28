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

// Reject an incomplete surface before updating the cached firmware address.
// A truncated low half is considered only for a window entirely above 4 GiB.
static inline uint64_t nvcRebaseBoot(uint64_t bar, uint64_t bytes, uint64_t base,
                                     uint32_t w, uint32_t h, uint32_t pitch, uint32_t depth)
{
    if (!base || bar <= UINT32_MAX || base > UINT32_MAX || bytes > UINT64_MAX-bar) return 0;
    const uint64_t low = uint32_t(bar);
    if (base < low || base-low >= bytes) return 0;
    const uint64_t candidate = bar+(base-low);
    return nvcBootFits(bar,bytes,candidate,w,h,pitch,depth) ? candidate : 0;
}
