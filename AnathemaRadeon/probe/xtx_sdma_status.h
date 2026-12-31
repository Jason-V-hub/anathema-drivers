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

// A successful read sequence only means the addresses and device checks
// succeeded. A pair of zeros cannot establish the state of either queue.
enum class Observation { unknown, enable_bits_clear, enable_bit_set };
inline Observation classify(const Snapshot &s, unsigned engine)
{
    if (engine >= 2) return Observation::unknown;
    uint32_t r=s.ring[engine], i=s.indirect[engine];
    if (!(r|i) || r==~0u || i==~0u) return Observation::unknown;
    return ((r|i)&1) ? Observation::enable_bit_set : Observation::enable_bits_clear;
}

template<class Current, class Read>
bool sample(const rp_result &r, unsigned dwords, Current current, Read read, Snapshot &out)
{
    out = {};
    if (!layout(r) || dwords <= gc+stride+ib) return false;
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
}
