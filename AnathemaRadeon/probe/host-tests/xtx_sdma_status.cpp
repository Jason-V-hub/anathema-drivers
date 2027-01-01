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
static_assert(regSDMA0_STATUS_REG==xtx_sdma::status0 && regSDMA1_STATUS_REG==xtx_sdma::status0+xtx_sdma::stride);
static_assert(regSDMA0_STATUS_REG_BASE_IDX==0 && regSDMA1_STATUS_REG_BASE_IDX==0);
static_assert(SDMA0_STATUS_REG__IDLE_MASK==1 && SDMA1_STATUS_REG__IDLE_MASK==1);
static_assert(regSDMA0_F32_CNTL==xtx_sdma::f32 && regSDMA1_F32_CNTL==xtx_sdma::f32+xtx_sdma::hyp_stride);
static_assert(regSDMA0_F32_CNTL_BASE_IDX==1 && regSDMA1_F32_CNTL_BASE_IDX==1);
static_assert(SDMA0_F32_CNTL__HALT_MASK==1 && SDMA1_F32_CNTL__HALT_MASK==1);
#endif
// Build valid v3 bytes even for the negative cases. The observation
// gate must reject the parsed layout before asking for any register.
static rp_result parsed(unsigned sdma1_base0, unsigned harvested, bool with_table=true)
{
    const ipdef ips[] = {
        {11,0,11,0,0,0,0,4}, {42,0,6,0,0,0,0,4}, {43,0,6,0,0,0,0,4}
    };
    size_t n=build(ips,3,3,0);
    assert(n==0xfc);
    w32(0xbc,0x1260);
    w32(0xd4,0x1260);
    w32(0xec,sdma1_base0);
    w32(0xc0,0xa000); w32(0xd8,0xa000); w32(0xf0,0xa000);
    w16(14,sum(0x60,n-0x60));

    if (with_table) {
        constexpr unsigned bytes=8+32*4;
        assert(n+bytes<=sizeof(bin));
        w32(n,0x56524148);
        w32(n+4,1);
        w16(n+8,harvested);
        w16(28,n); w16(30,sum(n,bytes)); w16(32,bytes);
        n+=bytes;
    }
    w16(10,n); w16(8,sum(10,n-10));

    rp_result r{};
    assert(!rp_parse_discovery(bin,n,&r,nullptr,0));
    assert(r.has_harvest_table==with_table);
    assert(r.count==3 && r.block[0].hw_id==11);
    for(unsigned i=0;i<3;++i) assert(r.block[i].base1==0xa000);
    assert(r.block[1].hw_id==42 && r.block[2].hw_id==43);
    assert(r.block[1].base0==0x1260 && r.block[2].base0==sdma1_base0);
    assert(!!r.block[1].harvest==(harvested==42));
    assert(!!r.block[2].harvest==(harvested==43));
    return r;
}

static void engine_pair(xtx_sdma::Field field, unsigned first, unsigned last)
{
    using namespace xtx_sdma;
    rp_result r=parsed(0x1260,0);
    unsigned checks=0, reads=0, lost=0, bad=0;
    Pair p{};
    auto current=[&] {assert(checks==reads); return ++checks!=lost;};
    auto read=[&](unsigned index) {
        assert(checks==reads+1 && reads<2 && index==(reads ? last : first));
        return ++reads==bad ? ~0u : reads;
    };
    auto run=[&](unsigned words) {
        checks=reads=0;
        p={{7,7}};
        bool ok=sample_pair(r,field,words,current,read,p);
        if (!ok) assert(!p.raw[0] && !p.raw[1]);
        return ok;
    };
    assert(run(last+1) && reads==2 && checks==3);
    assert(bit0(p,0)==Indication::set && bit0(p,1)==Indication::clear);
    assert(bit0(p,2)==Indication::unknown);
    assert(!run(last) && !checks && !reads);
    for (lost=1;lost<=3;lost++) assert(!run(last+1) && checks==lost && reads==lost-1);
    lost=0;
    for (bad=1;bad<=2;bad++) assert(!run(last+1) && checks==bad && reads==bad);
    bad=0;
    r=parsed(0x1260,0,false);
    assert(!run(last+1) && !checks && !reads);
    r=parsed(0x1260,0);
    Field saved=field;
    field=static_cast<Field>(99);
    assert(!run(last+1) && !checks && !reads);
    field=saved;
    for (unsigned i=0;i<3;++i) {
        r.block[i].harvest=1;
        assert(!run(last+1) && !reads);
        r.block[i].harvest=0;
        r.block[3]=r.block[i]; r.count=4;
        assert(!run(last+1) && !reads);
        r.count=3;
        if (field==Field::f32) {
            r.block[i].base1=0x1260;
            assert(!run(last+1) && !checks && !reads);
            r.block[i].base1=0xa000;
        }
    }
}

static void mixed_words()
{
    using namespace xtx_sdma;
    constexpr uint32_t words[]={0, 2, 3, ~0u};
    constexpr auto unknown=Observation::unknown, clear=Observation::enable_bits_clear,
                   set=Observation::enable_bit_set;
    // Rows are ring controls, columns are indirect-buffer controls.
    constexpr Observation expected[4][4]={
        {unknown, unknown, set, unknown},
        {unknown, clear,   set, unknown},
        {set,     set,     set, unknown},
        {unknown, unknown, unknown, unknown}
    };
    constexpr Indication bit[]={Indication::unknown, Indication::clear,
                                Indication::set, Indication::unknown};
    for (unsigned i=0; i<2; ++i) {
        Pair p={{2,2}};
        Snapshot s={{2,2},{2,2}};
        for (unsigned a=0; a<4; ++a) {
            p.raw[i]=s.ring[i]=words[a];
            assert(bit0(p,i)==bit[a] && bit0(p,1-i)==Indication::clear);
            for (unsigned b=0; b<4; ++b) {
                s.indirect[i]=words[b];
                assert(classify(s,i)==expected[a][b] && classify(s,1-i)==clear);
            }
        }
    }
}

int main() {
    mixed_words();
    engine_pair(xtx_sdma::Field::status,0x1285,0x1885);
    engine_pair(xtx_sdma::Field::f32,0xf89a,0xf8ba);
    // WideLab STATUS_REG reads from both engines. No live F32 sample.
    const xtx_sdma::Pair idle={{0,0}};
    for (unsigned n=0;n<2;++n) assert(bit0(idle,n)==xtx_sdma::Indication::unknown);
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
    auto current=[&] {assert(checks==reads); return ++checks!=stale;};
    auto read=[&](unsigned index) {
        const unsigned offsets[]={0x12e0,0x12ea,0x18e0,0x18ea};
        assert(checks==reads+1 && reads<4 && index==offsets[reads]);
        return ++reads==bad ? ~0u : reads;
    };
    xtx_sdma::Snapshot s{};
    auto run=[&](unsigned words=0x18eb) {
        reads=checks=0;
        s={{7,7},{7,7}};
        bool ok=xtx_sdma::sample(r,words,current,read,s);
        if(!ok) assert(!(s.ring[0]|s.ring[1]|s.indirect[0]|s.indirect[1]));
        return ok;
    };
    assert(run() && reads==4 && checks==5);
    assert(s.ring[0]==1 && s.indirect[0]==2 && s.ring[1]==3 && s.indirect[1]==4);
    r=parsed(0x1260,0,false);
    assert(!run() && !checks && !reads);
    r=parsed(0x1261,0);
    assert(!run() && !checks && !reads);
    r=parsed(0x1260,42);
    assert(!run() && !checks && !reads);
    r=parsed(0x1260,43);
    assert(!run() && !checks && !reads);
    r=parsed(0x1260,0);
    assert(run() && reads==4);
    assert(!run(0x18ea) && !reads);
    for(unsigned i=1;i<=5;i++) {stale=i; assert(!run() && checks==i && reads==i-1);}
    stale=0;
    for(unsigned i=1;i<=4;i++) {bad=i; assert(!run() && checks==i && reads==i);}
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
