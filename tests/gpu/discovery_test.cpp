// SPDX-License-Identifier: MIT
#include "AnathemaFB/amd/discovery.h"
#include <assert.h>
#include <stdio.h>
using namespace AnaSDMA;

struct Sample {
    uint8_t data[256] = {};
    unsigned size = 0;
    void word(unsigned at, unsigned v) { data[at]=uint8_t(v); data[at+1]=uint8_t(v>>8); }
    void finish() {
        word(10,size); word(16,size-60); word(66,size-60);
        unsigned total = 0;
        for (unsigned i=60;i<size;i++) total += data[i];
        word(14,total);
        for (unsigned i=10;i<60;i++) total += data[i];
        word(8,total);
    }
    explicit Sample(bool wide) {
        word(0,0x1407); word(2,0x2821); word(4,1); word(12,60);
        word(60,0x5049); word(62,0x5344); word(64,wide ? 4 : 3);
        word(72,2); word(76,140); word(78,1); data[138]=wide;
        word(142,2);
        const unsigned stride = wide ? 8 : 4;
        word(144,11); data[147]=2; data[148]=wide ? 11 : 10; data[149]=wide ? 0 : 3;
        unsigned other=152+stride*2;
        word(other,91); data[other+3]=1;
        unsigned die=other+8+stride;
        word(80,die); word(die,1); word(die+2,1);
        word(die+4,42); data[die+7]=1; data[die+8]=wide ? 6 : 5; data[die+9]=wide ? 0 : 2;
        size=die+12+stride;
        finish();
    }
};
static void reject(Sample s, unsigned pos, unsigned val) {
    s.data[pos]=uint8_t(val); s.finish();
    Discovery d={{11,0,0},{6,0,0},Engine::V60};
    assert(!discover(s.data,s.size,d));
    assert(d.engine==Engine::Unknown && !d.sdma.major && !d.graphics.major);
}
static void run(bool wide) {
    Sample s(wide);
    Discovery d={};
    assert(!discover(nullptr,0,d));
    for(unsigned i=0;i<s.size;i++) assert(!discover(s.data,i,d));
    for(unsigned i=0;i<s.size;i++) {
        // The container version (bytes 4..7) is outside both checksums.
        // Record layout is selected by the separately checked table version.
        if (i>=4 && i<8) continue;
        Sample bad=s; bad.data[i]^=1;
        assert(!discover(bad.data,bad.size,d));
    }
    assert(discover(s.data,s.size,d));
    if (!wide) {
        Sample narrow=s; narrow.word(64,4); narrow.finish();
        assert(discover(narrow.data,narrow.size,d) && d.engine==Engine::V52);
    }
    assert(d.engine==(wide?Engine::V60:Engine::V52));
    assert(d.graphics.major==(wide?11:10));
    uint32_t packet[7]={};
    assert(copy32(d.engine,{0x100000000,4096,256},{0x200000000,4096,256},64,16,packet,7)==7);
    assert(packet[1]==4095 && packet[4]==1 && packet[6]==2);
    const unsigned die=s.data[80];
    reject(s,64,5); reject(s,72,17); reject(s,72,0);
    reject(s,76,139); reject(s,80,140); reject(s,80,255);
    reject(s,78,0); reject(s,die,4); reject(s,die+2,2);
    reject(s,144,91); reject(s,147,255); reject(s,die+4,11);
    reject(s,die+6,1); reject(s,die+7,0); reject(s,die+7,255);
    reject(s,die+8,7); reject(s,die+9,4);
    // Repeat with recomputed checksums to exercise nested length handling.
    for(unsigned i=60;i<s.size;i++) for(unsigned x=0;x<256;x++) {
        Sample m=s; m.data[i]=uint8_t(x); m.finish();
        if (!discover(m.data,m.size,d)) assert(d.engine==Engine::Unknown);
        else assert(d.graphics.major && (d.engine==Engine::V52 || d.engine==Engine::V60));
    }
}
int main() { run(false); run(true); puts("AMD discovery v3/v4 and copy selection passed"); }
