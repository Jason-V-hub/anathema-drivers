// SPDX-License-Identifier: MIT
// Compile the actual diagnostic branch with stand-ins for IOKit.
#include "AnathemaFB/navi31.h"
#include <stdio.h>
#include <assert.h>
#include <string.h>
using UInt8 = uint8_t;
using IOByteCount = uint64_t;
enum { kIOPCIConfigBaseAddress0=16, kIOMemoryMapperNone=1, kIOReturnSuccess=0 };
static uint32_t naviFlag, allFlag;
static char logLine[256];
#define FB_LOG(...) snprintf(logLine,sizeof(logLine),__VA_ARGS__)
static bool PE_parse_boot_argn(const char *name, uint32_t *value, size_t bytes)
{
    assert(bytes==4);
    assert(!strcmp(name,"annavi31") || !strcmp(name,"angpudiag"));
    *value=!strcmp(name,"annavi31") ? naviFlag : allFlag;
    return *value!=0;
}
struct PE_Video { uint64_t v_baseAddr, v_width, v_height, v_rowBytes, v_depth; };
struct IODeviceMemory {
    uint64_t bar, len, span;
    uint64_t getLength() { return len; }
    uint64_t getPhysicalSegment(unsigned at, IOByteCount *size, int mapper) {
        assert(!at && mapper==kIOMemoryMapperNone);
        *size=span;
        return bar;
    }
};
struct Fake {
    IODeviceMemory mem;
    int expected, reads=0;
    bool missing=false, noConsole=false;
    IODeviceMemory *getDeviceMemoryWithRegister(UInt8 r) {
        assert(r==expected); ++reads; return missing ? nullptr : &mem;
    }
    Fake *getPlatform() { return this; }
    int getConsoleInfo(PE_Video *v) {
        *v={0x120000001ULL,1024,768,4096,32}; return noConsole;
    }
    // nullptr means decline. this means continue to the stock probe policy.
    void *probe(uint16_t vendor, uint16_t device) {
        logLine[0]=0;
        Fake *pci=this;
#include "diag_branch.inc"
        return this;
    }
};
int main() {
    const uint16_t vendors[]={0x1002,0x1002,0x10de}, ids[]={0x744c,0x13c0,0x2f04};
    const uint64_t bars[]={0x120000000ULL,0x140000000ULL,0x160000000ULL};
    for (int i=0;i<3;i++) {
        Fake p{{bars[i],0x10000000,0x10000000},i==2?20:16};
        auto run=[&](){assert(p.probe(vendors[i],ids[i])==nullptr);};
        allFlag=naviFlag=0; run(); assert(!logLine[0] && !p.reads);
        naviFlag=1; run(); assert(p.reads==(i==0));
        naviFlag=0; allFlag=1; run();
        assert(strstr(logLine,i==0?"geometry fits":"console outside aperture"));
        puts(logLine);
        p.missing=true; run(); assert(strstr(logLine,"missing"));
        p.missing=false; p.noConsole=true; run(); assert(strstr(logLine,"missing"));
        p.noConsole=false; p.mem.span=4096; run(); assert(strstr(logLine,"incomplete"));
        assert(p.probe(0x1af4,0x1050)==&p && !logLine[0]);
    }
}
