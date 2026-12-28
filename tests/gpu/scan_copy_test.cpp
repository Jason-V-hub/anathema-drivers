// SPDX-License-Identifier: MIT
// Run the real scanpipe fallback against two padded in-memory surfaces.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "NVClean/src/kext/scanq.h"

enum { kernel_task, kIOMapAnywhere=1, kIOMapReadOnly=2, kIOMapUnique=4 };
static uint64_t mk_now_ns() { return 0; }
struct IOMemoryMap {
    uint8_t *bytes;
    uintptr_t getVirtualAddress() { return (uintptr_t)bytes; }
    void release() {}
};
struct Memory {
    uint8_t *bytes;
    uint64_t size;
    IOMemoryMap map;
    uint64_t getLength() const { return size; }
    IOMemoryMap *createMappingInTask(int,int,int,uint64_t offset,uint64_t len) {
        assert(offset<=size && len<=size-offset);
        map.bytes=bytes+offset;
        return &map;
    }
};
struct AnaScanoutFrame {
    Memory *md;
    uint64_t mdOffset;
    uint32_t w,h,stride,format;
};
struct ScanPipe {
    uint8_t *va;
    uint32_t w,h,pitch;
    uint64_t second;
    bool atSecond;
    uint64_t mapNs;
};
#include "scan_copy.inc"

int main()
{
    constexpr uint32_t guard=0x5a5a5a5a;
    uint32_t input[]={guard,1,2,guard,3,4};
    Memory memory{(uint8_t *)input,sizeof(input),{}};
    AnaScanoutFrame frame{&memory,4,2,2,12,0};
    uint32_t screens[32];
    ScanPipe pipe{(uint8_t *)screens,3,3,16,64,false,0};
    for(unsigned side=0;side<2;side++) {
        pipe.atSecond=side!=0;
        for(unsigned rows=1;rows<=2;rows++) {
            memory.size=sizeof(input)-(rows==1 ? 1 : 0);
            memset(screens,0x5a,sizeof(screens));
            assert(copy(&pipe,frame));
            for(unsigned i=0;i<32;i++) {
                unsigned x=i%4,y=(i%16)/4;
                uint32_t want=guard;
                if (i/16==side && y<3 && x<3)
                    want=(y<rows && x<2) ? input[1+y*3+x] : 0;
                if (screens[i]!=want) {
                    printf("wrong pixel on buffer %u at %u,%u while displaying %u\n",i/16,x,y,side);
                    return 1;
                }
            }
        }
    }
    puts("scanout fallback: visible pixels, borders, padding and inactive buffer passed");
}
