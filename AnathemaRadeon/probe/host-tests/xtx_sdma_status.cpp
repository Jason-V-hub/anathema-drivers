// SPDX-License-Identifier: MIT
extern "C" {
#include "../radeon_probe.h"
}
#include "../xtx_sdma_status.h"
#include "discovery_fixture.h"
#include <cassert>
#include <cstdio>
#ifdef CHECK_GC
#include "gc/gc_11_0_0_offset.h"
#include "gc/gc_11_0_0_sh_mask.h"
#define CHECK_QUEUE(n) \
static_assert(regSDMA##n##_QUEUE0_RB_CNTL == xtx_sdma::rb + (n)*xtx_sdma::stride); \
static_assert(regSDMA##n##_QUEUE0_IB_CNTL == xtx_sdma::ib + (n)*xtx_sdma::stride); \
static_assert(regSDMA##n##_QUEUE0_RB_CNTL_BASE_IDX == 0 && regSDMA##n##_QUEUE0_IB_CNTL_BASE_IDX == 0); \
static_assert(SDMA##n##_QUEUE0_RB_CNTL__RB_ENABLE_MASK == 1 && SDMA##n##_QUEUE0_IB_CNTL__IB_ENABLE_MASK == 1)
CHECK_QUEUE(0);
CHECK_QUEUE(1);
#endif
// Build valid v3 bytes even for the negative cases. The observation
// gate must reject the parsed layout before asking for any register.
static rp_result parsed(unsigned base1, unsigned harvested)
{
    const ipdef ips[] = {
        {11,0,11,0,0,0,0,4}, {42,0,6,0,0,0,0,4}, {43,0,6,0,0,0,0,4}
    };
    size_t n=build(ips,3,3,0);
    assert(n==0xfc);
    w32(0xbc,0x1260);
    w32(0xd4,0x1260);
    w32(0xec,base1);
    w16(14,sum(0x60,n-0x60));

    constexpr unsigned bytes=8+32*4;
    assert(n+bytes<=sizeof(bin));
    w32(n,0x56524148);
    w32(n+4,1);
    w16(n+8,harvested);
    w16(28,n); w16(30,sum(n,bytes)); w16(32,bytes);
    n+=bytes;
    w16(10,n); w16(8,sum(10,n-10));

    rp_result r{};
    assert(!rp_parse_discovery(bin,n,&r,nullptr,0));
    assert(r.count==3 && r.block[0].hw_id==11);
    assert(r.block[1].hw_id==42 && r.block[2].hw_id==43);
    assert(r.block[1].base0==0x1260 && r.block[2].base0==base1);
    assert(!!r.block[1].harvest==(harvested==42));
    assert(!!r.block[2].harvest==(harvested==43));
    return r;
}

int main() {
    using xtx_sdma::Observation;
    xtx_sdma::Snapshot recorded{};
    assert(classify(recorded,0)==Observation::unknown);
    assert(classify(recorded,1)==Observation::unknown);
    recorded.ring[0]=0x40800; recorded.indirect[0]=0x100;
    assert(classify(recorded,0)==Observation::enable_bits_clear);
    assert(classify(recorded,1)==Observation::unknown);
    recorded.indirect[0]|=1;
    assert(classify(recorded,0)==Observation::enable_bit_set);
    recorded.ring[1]=1;
    assert(classify(recorded,1)==Observation::enable_bit_set);
    recorded.indirect[1]=~0u;
    assert(classify(recorded,1)==Observation::unknown);
    assert(classify(recorded,2)==Observation::unknown);
    rp_result r=parsed(0x1260,0);
    unsigned checks=0,reads=0,stale=0,bad=0;
    auto current=[&] {return ++checks!=stale;};
    auto read=[&](unsigned index) {
        const unsigned offsets[]={0x12e0,0x12ea,0x18e0,0x18ea};
        assert(reads<4 && index==offsets[reads]);
        return ++reads==bad ? ~0u : reads;
    };
    xtx_sdma::Snapshot s{};
    auto run=[&](unsigned words=0x18eb) {
        reads=checks=0;
        bool ok=xtx_sdma::sample(r,words,current,read,s);
        if(!ok) assert(!(s.ring[0]|s.ring[1]|s.indirect[0]|s.indirect[1]));
        return ok;
    };
    assert(run() && reads==4 && checks==5);
    assert(s.ring[0]==1 && s.indirect[0]==2 && s.ring[1]==3 && s.indirect[1]==4);
    r=parsed(0x1261,0);
    assert(!run() && !checks && !reads);
    r=parsed(0x1260,42);
    assert(!run() && !checks && !reads);
    r=parsed(0x1260,43);
    assert(!run() && !checks && !reads);
    r=parsed(0x1260,0);
    assert(run() && reads==4);
    assert(!run(0x18ea) && !reads);
    for(unsigned i=1;i<=5;i++) {stale=i; assert(!run() && reads==i-1);}
    stale=0;
    for(unsigned i=1;i<=4;i++) {bad=i; assert(!run() && reads==i);}
    bad=0;
    for(unsigned i=0;i<3;i++) {
        auto &b=r.block[i];
        // A plausible block count must not hide a missing GC or SDMA engine.
        const auto id=b.hw_id;
        assert(run() && reads==4);
        b.hw_id=99;
        assert(!run() && !checks && !reads);
        b.hw_id=id;
#define FAULT(x) ++b.x; assert(!run() && !reads); --b.x
        FAULT(instance); FAULT(die); FAULT(harvest); FAULT(major);
        FAULT(minor); FAULT(revision); FAULT(num_base); FAULT(base0);
#undef FAULT
        r.block[3]=b; r.count=4; assert(!run() && !reads); r.count=3;
    }
    r.count=2; assert(!run() && !reads);
    puts("SDMA status address order, BAR bounds, identity loss and discovery faults passed");
}
