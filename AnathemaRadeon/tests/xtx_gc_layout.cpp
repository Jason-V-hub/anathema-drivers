// SPDX-License-Identifier: MIT
// Fixed, synthetic discovery records. No PCI mapping or firmware input.
extern "C" {
#include "../probe/radeon_probe.h"
}
#include "../probe/host-tests/discovery_fixture.h"
#include "../probe/xtx_sdma_status.h"
#include "xtx_gc_fixture.h"
#include "xtx_gc_range.h"
#include <cstdio>

namespace {
constexpr size_t ip = 0x60, first = 0xbc, stride = 24, hub = first + 3*stride;
constexpr size_t harv = hub + 8, gc = harv + 136, size = gc + 132;

uint32_t get(size_t i)
{
    assert(i <= sizeof(bin) - 4);
    return bin[i] | uint32_t(bin[i+1]) << 8 |
           uint32_t(bin[i+2]) << 16 | uint32_t(bin[i+3]) << 24;
}

void finalize()
{
    w16(14, sum(ip, harv-ip));
    w16(30, sum(harv, gc-harv));
    w16(22, sum(gc, size-gc));
    w16(8, sum(10, size-10));
}

void fixture()
{
    const ipdef blocks[] = {
        {11,0,11,0,0,0,0,4}, {42,0,6,0,0,0,0,4},
        {43,0,6,0,0,0,0,4}, {34,0,3,0,0,0,0,2}
    };
    assert(build(blocks, 4, 3, 0) == harv);
    xtx_c8_segments(first, first+stride, first+2*stride, hub);
    w32(harv, 0x56524148); w32(harv+4, 1);
    w16(28, harv); w16(32, gc-harv);
    assert(xtx_c8_gc_table(gc) == size);
    w16(10, size);
    finalize();
}

bool parse(rp_result &out, size_t length = size)
{
    char err[96] = {};
    out = {};
    return rp_parse_discovery(bin, length, &out, err, sizeof(err)) == 0;
}

// A successful P0 parse alone allows missing optional tables. Compare
// exactly this fixture, including its fourth segment, absent from rp_block.
bool matches(const rp_result &r)
{
    const size_t offset = get(20) & 0xffff;
    if (!xtx_sdma::layout(r) || !r.has_harvest_table || r.count != 4 ||
        r.bin_size < size || r.bin_size > sizeof(bin) || offset < gc ||
        offset > size_t(r.bin_size)-132 || (get(24)&0xffff) != 132 ||
        get(offset) != 0x4347 || get(offset+4) != 0x00020001 || get(offset+8) != 132)
        return false;
    for (unsigned i=0; i<3; ++i) {
        const auto &b = r.block[i];
        if (b.hw_id != (i ? 41+i : 11) || b.base1 != 0xa000 ||
            b.base2 != 0x1c000 || get(first+i*stride+12) != 0x2402c00)
            return false;
    }
    const auto &m = r.block[3];
    if (m.hw_id != 34 || m.instance || m.die || m.harvest || m.major != 3 ||
        m.minor || m.revision || m.num_base != 2 || m.base0 != 0x1a000 ||
        m.base1 != 0x2408800 || m.base2) return false;

    const uint32_t se = get(offset+12), arrays = get(offset+76);
    const uint32_t a = get(offset+16), b = get(offset+20), rb = get(offset+24);
    return se == 6 && arrays == 2 && a == 4 && b == 0 && rb == 4 &&
           se*arrays*2*(a+b) == 96 && se*rb == 24 &&
           get(offset+28) == 24 && get(offset+56) == 32 && get(offset+72) == 1 &&
           get(offset+80) == 4 && get(offset+84) == 4 && get(offset+88) == 8 &&
           get(offset+92) == 24 && get(offset+96) == 96 && get(offset+100) == 2 &&
           get(offset+108) == 1 && get(offset+120) == 4 && get(offset+128) == 6144;
}

void aperture(const rp_result &r)
{
    const auto &hub0 = r.block[3];
    assert(xtx_c8_direct(hub0.base0, 0) && !xtx_c8_direct(hub0.base1, 0));
    for (unsigned i=0; i<3; ++i) {
        const auto &b = r.block[i];
        assert(xtx_c8_direct(b.base0, 0) && xtx_c8_direct(b.base1, 0));
        assert(xtx_c8_direct(b.base2, 0) && !xtx_c8_direct(get(first+i*stride+12), 0));
    }
    assert(xtx_c8_direct(0xa000, 0x35fff) && !xtx_c8_direct(0xa000, 0x36000));
    assert(!xtx_c8_direct(0, 0) && !xtx_c8_direct(0x40000, 0));
    assert(!xtx_c8_direct(0xffffffff, 2) && !xtx_c8_direct(0x1260, 0xffffffff));
    // Route the probe's F32 observation to an exact two-element RAM script.
    unsigned reads = 0;
    auto read = [&](unsigned word) {
        assert(reads < 2 && word == 0xf89a + 0x20*reads);
        return 2u + reads++;
    };
    xtx_sdma::Pair result{};
    auto sample = [&](unsigned words) {
        return xtx_sdma::sample_pair(r, xtx_sdma::Field::f32, words,
                                     [] { return true; }, read, result);
    };
    assert(!sample(0xf8ba) && !reads);
    assert(sample(0xf8bb) && reads == 2 && result.raw[0] == 2 && result.raw[1] == 3);
    assert(xtx_sdma::bit0(result,0) == xtx_sdma::Indication::clear);
    assert(xtx_sdma::bit0(result,1) == xtx_sdma::Indication::set);
    assert(!sample(0xf8ba) && !result.raw[0] && !result.raw[1] && reads == 2);
}
} // namespace

int main()
{
    rp_result r{};
    fixture();
    assert(parse(r) && matches(r));
    aperture(r);

    // Keep every inner checksum and length valid. The previous test
    // changed a GC field, so the GC check alone could catch that error.
    for (unsigned bit = 0; bit < 16; ++bit) {
        char err[96] = {};
        bin[8 + bit/8] ^= 1u << (bit%8);
        assert(rp_parse_discovery(bin, size, &r, err, sizeof(err)) == -22);
        assert(!r.count && !strcmp(err, "binary checksum"));
        bin[8 + bit/8] ^= 1u << (bit%8);
        assert(parse(r) && matches(r));
    }

    assert(!parse(r, size-1));
    bin[gc+12] ^= 1;
    assert(!parse(r));
    w16(8, sum(10, size-10));
    assert(!parse(r)); // Bad GC checksum even when the outer checksum is good.

    fixture();
    w16(20, 0); w16(22, 0); w16(24, 0);
    w16(8, sum(10, size-10));
    assert(parse(r) && !matches(r));
    // Correctness should not depend on assigning GC the very next byte.
    fixture();
    constexpr size_t gap = 32;
    memmove(bin+gc+gap, bin+gc, 132);
    memset(bin+gc, 0, gap);
    w16(20, gc+gap); w16(10, size+gap);
    w16(8, sum(10, size+gap-10));
    assert(parse(r, size+gap) && matches(r));
    // Padding belongs to the outer sum alone. Repair only that sum.
    bin[gc+gap-1] = 1;
    assert(!parse(r, size+gap));
    w16(8, sum(10, size+gap-10));
    assert(parse(r, size+gap) && matches(r));

    // The generic parser may reject inconsistent lengths itself.
    fixture();
    w16(24, 133); finalize();
    assert(!parse(r) || !matches(r));
    unsigned changed = 0;
    auto different = [&](size_t off) {
        fixture();
        bin[off] ^= 1;
        finalize();
        assert(parse(r) && !matches(r));
        ++changed;
    };
    const unsigned fields[] = {4,6,12,16,20,24,28,56,72,76,80,84,88,92,96,100,108,120,128};
    for (unsigned off : fields) different(gc+off);
    for (unsigned i=0; i<3; ++i)
        for (unsigned j=0; j<4; ++j) different(first+stride*i+4*j);
    different(hub); different(hub+4);
    fixture();
    w16(harv+8, 43); finalize();
    assert(parse(r) && r.block[2].harvest && !matches(r));
    std::printf("XTX C8 discovery: 96 CU, 24 RB, %u changed layouts distinguished, RAM only\n", changed);
}
