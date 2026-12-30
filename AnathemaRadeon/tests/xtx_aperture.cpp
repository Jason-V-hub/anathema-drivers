// SPDX-License-Identifier: MIT
// Exercise the actual P0 aperture callback and discovery reader without hardware.
#include <assert.h>
#include <stdio.h>
#include <string.h>
extern "C" {
#include "../probe/radeon_probe.h"
}
using UInt8 = uint8_t;
using UInt32 = uint32_t;
constexpr int kernel_task=1, kIOMapAnywhere=2, kIOMapInhibitCache=4, kIOMapReadOnly=8;
constexpr uint64_t table=(24ULL<<30)-(64ULL<<10);
struct IOMemoryMap {
    uint32_t data[RP_DISCOVERY_TMR_SIZE/4]{};
    size_t bytes=sizeof(data);
    unsigned released=0;
    uint32_t *getVirtualAddress() { return data; }
    size_t getLength() { return bytes; }
    void release() { ++released; }
};
struct Memory {
    UInt32 tag=0x10;
    UInt32 getTag() { return tag; }
    uint64_t size=256ULL<<20;
    unsigned maps=0;
    IOMemoryMap map{};
    uint64_t getLength() { return size; }
    IOMemoryMap *createMappingInTask(int task,int addr,int flags,uint64_t off,size_t len) {
        assert(task==kernel_task && !addr && flags==14);
        assert(off==table && len==sizeof(map.data));
        ++maps;
        return &map;
    }
};
struct Regs { Memory *bar0mem; };
using IODeviceMemory = Memory;
struct IOService {
    Memory *items[4];
    unsigned getDeviceMemoryCount() { return 4; }
    Memory *getDeviceMemoryWithIndex(unsigned i) { return items[i]; }
};
#include "xtx_aper.inc"
static void descriptors() {
    Memory zero{}, five{}, two{}, other{};
    zero.tag=0x03000010;
    five.tag=0x02000024;
    two.tag=0x18;
    auto check=[](IOService pci, UInt8 reg, UInt8 duplicate, Memory *aperture, Memory *registers) {
        Memory *a=nullptr, *r=nullptr;
        assert(discoveryBars(&pci,reg,a,r)==duplicate && a==aperture && r==registers);
    };
    check({{&five,nullptr,&zero,&two}},0x24,0,&zero,&five);
    check({{&zero,&five,&two,&five}},0x18,0,&zero,&two);
    check({{&five}},0x24,0,nullptr,&five);
    check({{&zero}},0x24,0,&zero,nullptr);
    // Distinct descriptors carrying the same low tag in either order.
    check({{&zero,&five,&other}},0x24,0x10,nullptr,nullptr);
    check({{&other,&five,&zero}},0x24,0x10,nullptr,nullptr);
    other.tag=0x24;
    check({{&zero,&five,&other}},0x24,0x24,nullptr,nullptr);
    check({{&other,&zero,&five}},0x24,0x24,nullptr,nullptr);
    check({{&zero,&two,&two}},0x18,0x18,nullptr,nullptr);
    assert(!zero.maps && !five.maps && !two.maps && !other.maps);
}
static uint32_t readMock(void *,uint32_t reg) {
    if (reg==RP_mmMP0_SMN_C2PMSG_33) return 0x80000000u;
    assert(reg==RP_mmRCC_CONFIG_MEMSIZE);
    return 24*1024;
}
static void noWrite(void *,uint32_t,uint32_t) { assert(false); }
static void noSleep(void *,unsigned) { assert(false); }
int main() {
    descriptors();
    Memory mem{};
    Regs regs{&mem};
    rp_mmio ops{&regs,readMock,noWrite,aper,noSleep,0};
    uint8_t buf[RP_DISCOVERY_TMR_SIZE];
    auto run=[&](int want,unsigned maps) {
        uint32_t mb=0,msg=0;
        char err[160]={};
        memset(buf,0xa5,sizeof buf);
        assert(rp_read_discovery(&ops,buf,sizeof buf,&mb,&msg,err,sizeof err)==want);
        assert(mb==24576 && msg==0x80000000u);
        assert(mem.maps==maps && mem.map.released==maps);
        if (want<0) { for (auto b:buf) assert(b==0xa5); }
        else assert(!memcmp(buf,mem.map.data,sizeof buf));
    };
    run(-1,0);
    mem.size=table+sizeof buf-1;
    run(-1,0);
    mem.size++;
    mem.map.bytes--;
    run(-1,1);
    mem.map.bytes++;
    mem.map.data[0]=0x12345678;
    mem.map.data[sizeof buf/4-1]=0x87654321;
    run(RP_SRC_APERTURE,2);
    mem.size=32ULL<<30;
    run(RP_SRC_APERTURE,3);
    puts("P0 BAR selection and five XTX aperture cases passed");
}
