// SPDX-License-Identifier: MIT
// One synthetic console on each possible pipe. No hardware access.
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include "../scanout/apu_primary.h"

using namespace AnaSDMA;
using P = ApuPrimary;

static void compare(unsigned n, bool bar)
{
    constexpr uint64_t mib = 1ULL << 20;
    const ApuConsole c{4096,1920,1080,8192,32};
    const uint64_t bytes = c.rowBytes*c.height;
    xkpi_fbguard_in g{};
    g.fb_base_mc = 0x1200000000;
    g.aper_base = 8ULL << 30;
    g.vram_size = 512*mib;
    g.bar0_base = 32ULL << 30;
    g.bar0_size = 256*mib;
    g.gop_addr = (bar ? g.bar0_base : g.aper_base)+8*mib;
    g.gop_size = bytes+c.offset;
    for (auto &p : g.pipe) p.hubp_blank = 1;
    g.pipe[n] = {1,0,0x1200801000,2048,1920,1080,8};

    P s{};
    s.pipe = n;
    s.present = (1u << P::Count)-1;
    auto &w = s.word;
    for (unsigned i=0; i<4; ++i) w[P::Hubp0+i] = 1;
    w[P::Hubp0+n] = n << 4;
    w[P::Otg0+n] = 1;
    w[P::Config] = 8;
    w[P::Size] = 1080u << 16 | 1920;
    w[P::Pitch] = 2047;
    w[P::Addr] = w[P::Earliest] = w[P::InUse] = 0x801000;
    w[P::AddrHi] = w[P::EarliestHi] = w[P::InUseHi] = 0x12;
    ApuPicture picture{};
    assert(matchApuPrimary(g,c,s,picture));
    assert(picture.pipe == n && picture.offset == 8*mib+c.offset && picture.bytes == bytes);
    assert(picture.reserveEnd == 8*mib+g.gop_size);

    const P good = s;
    auto refuse = [&] {
        ApuPicture out{1,2,3,4};
        assert(!matchApuPrimary(g,c,s,out));
        assert(!out.offset && !out.bytes && !out.reserveEnd && !out.pipe);
        s = good;
    };
    for (unsigned i=0; i<P::Count; ++i) {
        s.present ^= 1u << i; refuse();
        w[i] = UINT32_MAX; refuse();
    }
    s.present |= 1u << P::Count; refuse();
    s.pipe = 4; refuse();
    s.pipe = (n+1)%4; refuse();
    for (unsigned i=0; i<4; ++i) {
        w[P::Hubp0+i] ^= 1; refuse();
        w[P::Otg0+i] ^= 1; refuse();
    }
    w[P::Config] ^= 1; refuse();
    w[P::Config] |= 0x100; refuse();
    w[P::Config] |= 0x400; refuse();
    w[P::Tiling] = 1; refuse();
    w[P::Control] = 2; refuse();
    w[P::Start] = 1; refuse();
    w[P::Start] = 1u << 16; refuse();
    w[P::Size] ^= 1; refuse();
    w[P::Pitch] ^= 1; refuse();
    w[P::Flip] = 0x100; refuse();
    w[P::Cursor] = 1; refuse();
    for (unsigned bit=1; bit<=8; bit<<=1) {
        w[P::Hubp0+n] ^= bit << 4; refuse();
        w[P::Vmid] = bit; refuse();
        w[P::EarliestHi] |= bit << 28; refuse();
        w[P::InUseHi] |= bit << 28; refuse();
    }
    for (auto field : {P::Addr,P::Earliest,P::InUse}) {
        w[field] ^= 4; refuse();
        w[field+1] ^= 0x100; refuse(); // only bit 40 changes
    }
    // All three agree with one another but disagree with the guard.
    w[P::Addr] = w[P::InUse] = w[P::Earliest] = 0x802000; refuse();
    // Idle surfaces can retain old pictures. Their timing must still be off.
    auto &idle = g.pipe[(n+1)%4];
    idle.addr = 0x1200001000;
    idle.format = 8;
    w[P::InUseHi] |= 1u << 16; // outside the address and VMID
    assert(matchApuPrimary(g,c,s,picture));
    idle.otg_enabled = 1; refuse();
    idle.otg_enabled = 0;
    g.gop_addr += 4; refuse();
}

int main()
{
    for (unsigned n=0; n<4; ++n) for (bool bar : {false,true}) compare(n,bar);
    puts("APU primary and console comparison passed");
}
