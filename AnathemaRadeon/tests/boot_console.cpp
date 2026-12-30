// SPDX-License-Identifier: MIT
// Exercise the real XNU console conversion and VRAM guard with synthetic values.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <strings.h>
extern "C" {
#include "../xb/xb.h"
#include "../lkpi/xkpi_fbguard.h"
}

// Only field values matter here. This does not model the platform ABI.
struct PE_Video {
    uint64_t v_baseAddr, v_rowBytes, v_width, v_height, v_depth, v_offset, v_length;
};
static PE_Video picture;
static int PE_current_console(PE_Video *v) { *v = picture; return 0; }
uint64_t xb_vtophys(const void *) { assert(false); return 0; }

#include "boot_console.inc"

int main()
{
    constexpr uint64_t mib = 1ULL << 20, base = 0x900000000ULL;
    xkpi_fbguard_in in{};
    xkpi_fbguard_out out{};
    in.vram_size = 512 * mib;
    in.bar0_base = base;
    in.bar0_size = 256 * mib;
    uint32_t width, height, row, depth;
    auto read = [&] {
        return xb_boot_fb(&in.gop_addr, &in.gop_size, &width, &height, &row, &depth);
    };
    assert(read() == -1);
    // The firmware changed to a padded 1080p mode. No lit pipe supplies a second bound.
    picture = {base + 1, 8192, 1920, 1080, 32, 4096, 3 * mib};
    const uint64_t frame = 8192 * 1080;
    for (uint64_t length : {3 * mib, uint64_t(0), frame, 16 * mib}) {
        picture.v_length = length;
        assert(read() == 0 && in.gop_addr == base);
        assert(width == 1920 && height == 1080 && row == 8192 && depth == 32);
        assert(in.gop_size == 4096 + (length == 16 * mib ? 16 * mib : frame));
        assert(xkpi_fbguard_plan(&in, &out) && out.gop_counted && !out.scanning);
        assert(out.reserve_end == in.gop_size);
    }
    // The old length fits here but the new picture crosses BAR0.
    picture.v_length = 3 * mib;
    picture.v_baseAddr = base + in.bar0_size - 4 * mib;
    assert(read() == 0 && !xkpi_fbguard_plan(&in, &out));

    // Firmware reports through the last visible pixel, omitting 512 bytes
    // of padding. A short prefix moves the full last row onto another page.
    picture.v_baseAddr = base;
    picture.v_offset = 128;
    picture.v_length = frame - (8192 - 1920 * 4);
    assert(read() == 0 && in.gop_addr == base && in.gop_size == frame + 128);
    assert(xkpi_fbguard_plan(&in, &out) && out.gop_counted && out.reserve_end == frame + 4096);
    // At the far edge the visible bytes fit, but the trailing padding does not.
    picture.v_baseAddr = base + in.bar0_size - frame;
    assert(read() == 0 && !xkpi_fbguard_plan(&in, &out));
    picture.v_offset = 0;
    assert(read() == 0 && in.gop_size == frame);
    assert(xkpi_fbguard_plan(&in, &out) && out.gop_counted && out.reserve_end == in.bar0_size);

    // A console with an unrepresentable span is different from a missing console.
    picture.v_baseAddr = base;
    picture.v_offset = UINT64_MAX - frame + 1;
    assert(read() == XB_BOOT_FB_INVALID);
    picture.v_offset = 1;
    picture.v_length = UINT64_MAX;
    assert(read() == XB_BOOT_FB_INVALID);
    picture.v_offset = 0;
    picture.v_length = 0;
    picture.v_rowBytes = 1ULL << 63;
    assert(read() == XB_BOOT_FB_INVALID);
    puts("Radeon boot console span passed");
}
