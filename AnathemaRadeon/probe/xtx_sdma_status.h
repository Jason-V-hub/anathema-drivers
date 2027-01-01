// SPDX-License-Identifier: MIT
#pragma once
#include "radeon_probe.h"

// WideLab C8 observation only. Requires independent board, BAR, ownership
// and power checks. No MMIO writes, ring pointers or command submissions.
namespace xtx_sdma {
constexpr unsigned gc = 0x1260, stride = 0x600, rb = 0x80, ib = 0x8a;
struct Snapshot { uint32_t ring[2], indirect[2]; };

inline bool layout(const rp_result &r)
{
    if (r.count < 3 || r.count >= RP_MAX_BLOCKS || r.num_dies != 1 || r.ip_version != 3)
        return false;
    unsigned seen = 0;
    for (int n=0; n<r.count; ++n) {
        const auto &b = r.block[n];
        unsigned bit = b.hw_id==11 ? 1 : b.hw_id==42 ? 2 : b.hw_id==43 ? 4 : 0;
        if (!bit) continue;
        if ((seen & bit) || b.instance || b.die || b.harvest || b.num_base!=4 ||
            b.base0!=gc || b.major!=(bit==1 ? 11 : 6) || b.minor || b.revision)
            return false;
        seen |= bit;
    }
    return seen==7;
}

// The generic P0 result does not report whether the harvest table was
// parsed. Its block layout alone cannot justify sampling either engine.
inline bool observed_layout(const rp_result &r)
{
#ifdef RADEON_P0_XTX_ONLY
    return layout(r) && r.has_harvest_table;
#else
    (void)r;
    return false;
#endif
}

// A successful read sequence only means the addresses and device checks
// succeeded. A set enable bit is a reason to stop even if its peer is
// zero. Require two usable control words before reporting both bits clear.
enum class Observation { unknown, enable_bits_clear, enable_bit_set };
inline Observation classify(const Snapshot &s, unsigned engine)
{
    if (engine >= 2) return Observation::unknown;
    uint32_t r=s.ring[engine], i=s.indirect[engine];
    if (r==~0u || i==~0u) return Observation::unknown;
    if ((r|i)&1) return Observation::enable_bit_set;
    return r && i ? Observation::enable_bits_clear : Observation::unknown;
}

template<class Current, class Read>
bool sample(const rp_result &r, unsigned dwords, Current current, Read read, Snapshot &out)
{
    out = {};
    if (!observed_layout(r) || dwords <= gc+stride+ib) return false;
    Snapshot s{};
    for (unsigned i=0; i<2; ++i) {
        if (!current()) return false;
        s.ring[i] = read(gc+i*stride+rb);
        if (s.ring[i]==~0u || !current()) return false;
        s.indirect[i] = read(gc+i*stride+ib);
        if (s.indirect[i]==~0u) return false;
    }
    if (!current()) return false;
    out = s;
    return true;
}

#ifdef RADEON_P0_XTX_ONLY
// Replay each register class separately. A caller must independently verify
// power and firmware state before providing any live read callback.
enum class Field { status, f32 };
struct Pair { uint32_t raw[2]; };
enum class Indication { unknown, clear, set };
inline Indication bit0(const Pair &p, unsigned engine)
{
    if (engine>=2 || !p.raw[engine] || p.raw[engine]==~0u) return Indication::unknown;
    return p.raw[engine]&1 ? Indication::set : Indication::clear;
}

constexpr unsigned status0=0x25, hyp=0xa000, f32=0x589a, hyp_stride=0x20;
template<class Current, class Read>
bool sample_pair(const rp_result &r, Field field, unsigned dwords, Current current, Read read, Pair &out)
{
    out = {};
    if (!observed_layout(r)) return false;
    unsigned first, step;
    switch (field) {
    case Field::status:
        first=gc+status0; step=stride;
        break;
    case Field::f32:
        for (int i=0;i<r.count;++i) {
            const auto &b=r.block[i];
            if ((b.hw_id==11 || b.hw_id==42 || b.hw_id==43) && b.base1!=hyp) return false;
        }
        first=hyp+f32; step=hyp_stride;
        break;
    default: return false;
    }
    if (dwords<=first+step) return false;
    Pair temp{};
    for (unsigned n=0;n<2;++n) {
        if (!current()) return false;
        temp.raw[n]=read(first+n*step);
        if (temp.raw[n]==~0u) return false;
    }
    if (!current()) return false;
    out=temp;
    return true;
}
#endif
}
