// SPDX-License-Identifier: MIT
#include "AnathemaFB/navi31.h"
#include "NVClean/src/kext/bootfit.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main()
{
    auto x=diagGPU(0x1002,0x744c), r=diagGPU(0x1002,0x13c0), n=diagGPU(0x10de,0x2f04);
    assert(x==DiagGPU::Navi31 && r==DiagGPU::Integrated && n==DiagGPU::RTX5070);
    assert(diagEnabled(x,1,0) && !diagEnabled(r,1,0) && !diagEnabled(n,1,0));
    assert(!diagEnabled(diagGPU(0x1002,0x2f04),1,1));
    assert(!diagEnabled(diagGPU(0x10de,0x13c0),1,1));
    assert(diagBAR(x)==0 && diagBAR(r)==0 && diagBAR(n)==1);
    // Synthetic high addresses for the three aperture roles.
    const uint64_t bars[]={0x120000000ULL,0x140000000ULL,0x160000000ULL};
    const DiagGPU gpu[]={x,r,n};
    const uint64_t len=0x10000000,frame=3145728;
    for(unsigned i=0;i<3;i++) {
        assert(!diagEnabled(gpu[i],0,0) && diagEnabled(gpu[i],0,1) && !diagEnabled(gpu[i],2,2));
        for(unsigned j=0;j<3;j++) {
            assert((strcmp(n31Check(bars[i],len,bars[j],1024,768,4096,32),"geometry fits")==0)==(i==j));
            assert(nvcBootFits(bars[2],len,bars[j],1024,768,4096,32)==(j==2));
        }
        assert(!nvcBootFits(bars[i],len,uint32_t(bars[i]),1024,768,4096,32));
    }
    const uint64_t b=bars[2];
    const uint64_t low=uint32_t(b);
    assert(nvcRebaseBoot(b,len,low,1024,768,4096,32)==b);
    assert(nvcRebaseBoot(b,len,low+len-frame,1024,768,4096,32)==b+len-frame);
    assert(!nvcRebaseBoot(b,len,low+len-frame+1,1024,768,4096,32));
    assert(!nvcRebaseBoot(b,len,low-1,1024,768,4096,32));
    assert(!nvcRebaseBoot(b,len,bars[0],1024,768,4096,32));
    assert(!nvcRebaseBoot(b,len,uint32_t(bars[1]),1024,768,4096,32));
    assert(!nvcRebaseBoot(b,UINT64_MAX,low,1024,768,4096,32));
    assert(!nvcRebaseBoot(b,len,low,1024,768,0,32));
    assert(!nvcRebaseBoot(b,len,low,1024,768,4096,16));
    assert(nvcBootFits(b,len,b+len-frame,1024,768,4096,32));
    assert(!nvcBootFits(b,len,b+len-frame+1,1024,768,4096,32));
    assert(!nvcBootFits(b,len,b,1025,768,4096,32));
    assert(!nvcBootFits(b,len,b,1024,768,0,32));
    assert(!nvcBootFits(b,len,b,1024,768,4096,24));
    assert(!nvcBootFits(b,UINT64_MAX,b,1024,768,4096,32));
    puts("three GPU windows and boot ownership checks passed");
}
