// SPDX-License-Identifier: MIT
#pragma once
#include "sdma.h"

// Decode a caller-provided AMD discovery binary, never a PCI aperture.
// Only select a packet format. This does not authorize hardware submission.
namespace AnaSDMA {
struct Version {
    uint8_t major, minor, revision;
    bool matches(unsigned a, unsigned b) const { return major == a && minor == b; }
};
struct Discovery {
    Version graphics, sdma;
    Engine engine;
};
namespace detail {
inline uint16_t u16(const uint8_t *p) { return uint16_t(p[0] | (p[1] << 8)); }
inline uint32_t u32(const uint8_t *p) { return u16(p) | (uint32_t(u16(p+2)) << 16); }
inline uint16_t sum(const uint8_t *p, size_t n)
{
    uint16_t s = 0;
    for (size_t i=0; i<n; ++i) s = uint16_t(s + p[i]);
    return s;
}
}

// Conservative subset: one primary GC and SDMA0 instance, packed v3/v4
// records, monotonically ordered dies. Ignore unrelated IP blocks. Never
// return a partially parsed result, even if a later die is malformed.
inline bool discover(const uint8_t *p, size_t available, Discovery &result)
{
    using namespace detail;
    result = {};
    constexpr size_t directory = 60, header = 80;
    if (!p || available < directory || u32(p) != 0x28211407) return false;
    const size_t size = u16(p+10), off = u16(p+12);
    if (size > available || off < directory || off > size || size-off < header) return false;
    if (sum(p+10,size-10) != u16(p+8)) return false;
    const uint8_t *t = p + off;
    const size_t len = u16(t+6), version = u16(t+4), dies = u16(t+12);
    if (u32(t) != 0x53445049 || len < header || len > size-off ||
        (version != 3 && version != 4) || !dies || dies > 16) return false;
    if ((u16(p+16) && u16(p+16) != len) || sum(t,len) != u16(p+14)) return false;
    const size_t stride = version == 4 && (t[78] & 1) ? 8 : 4;
    Discovery found = {};
    for (size_t i=0; i<dies; ++i) {
        const uint8_t *entry = t+14+i*4;
        size_t pos = u16(entry+2);
        const size_t end = i+1 < dies ? u16(entry+6) : off+len;
        if (pos < off+header || end > off+len || pos > end || end-pos < 4) return false;
        for (size_t j=0; j<i; ++j)
            if (u16(entry) == u16(t+14+j*4)) return false;
        if (u16(p+pos) != u16(entry)) return false;
        const size_t blocks = u16(p+pos+2);
        pos += 4;
        for (size_t j=0; j<blocks; ++j) {
            if (end-pos < 8) return false;
            const uint8_t *ip = p+pos;
            const size_t bytes = 8 + stride*ip[3];
            if (bytes > end-pos) return false;
            pos += bytes;
            if (ip[2] != 0) continue;
            const uint16_t id = u16(ip);
            if (id != 11 && id != 42) continue;
            Version &v = id == 11 ? found.graphics : found.sdma;
            if (v.major || !ip[4] || !ip[3]) return false;
            v = {ip[4],ip[5],ip[6]};
        }
    }
    if (!found.graphics.major) return false;
    if (found.sdma.matches(5,2)) found.engine = Engine::V52;
    else if (found.sdma.matches(6,0)) found.engine = Engine::V60;
    else return false;
    result = found;
    return true;
}
}
