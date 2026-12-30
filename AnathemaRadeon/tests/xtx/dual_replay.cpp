// SPDX-License-Identifier: MIT
#include "scanout/discovered_copy.h"
#include "user/xtx/verify.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace AnaSDMA;
using Buffer=std::array<uint8_t,XTX_SIZE>;
using Command=std::array<uint32_t,8>;
constexpr uint64_t va=1ULL<<32;
// COPY_LINEAR, 57344 bytes minus one, control, two addresses, then NOP.
constexpr Command reference={1,0xdfff,0,0x1000,1,0x11000,1,0};
static Command planned[2];
extern "C" void exercise_client(uint32_t,int);
enum Delivery { Both, WrongSource, WrongDestination, Exchange, MissingXtx, MissingApu };
static Delivery mode;

static Command plan(bool discrete,const char *path)
{
    uint8_t bytes[10240];
    auto *file=std::fopen(path,"rb");
    assert(file);
    const size_t length=std::fread(bytes,1,sizeof bytes,file);
    assert(std::fgetc(file)==EOF && !std::ferror(file) && !std::fclose(file));
    ProbeOwner owner{1,discrete?2u:1u,7,0x1002,uint16_t(discrete?0x744c:0x13c0)};
    ProbeRecord capture{owner,bytes,length};
    rp_result scratch{};
    const Space active{owner.adapter,42,3,1ULL<<48};
    Binding src{active,1,true,true,false},dst{active,2,true,false,true};
    // Same 14 pages of pixels as the guarded offscreen copy, in two spans.
    AnaScanoutFrame f{};
    f.mdOffset=XTX_GUARD; f.w=1024; f.h=14; f.stride=4096;
    f.format=0x42475241; f.need=XTX_BYTES;
    Mapping spans[]={{va,8192},{va+8192,XTX_SIZE-8192}};
    const Head head{{va+XTX_SIZE+XTX_GUARD,XTX_BYTES},f.w,f.h,f.stride,f.format};
    Command cmd{};
    auto build=[&] {
        return planDiscovered(capture,owner,scratch,f,active,src,spans,2,dst,head,cmd.data(),words);
    };
    const auto peer=3-owner.adapter;
    Command untouched;
    untouched.fill(0xdeadbeef);
    cmd=untouched;
    auto reject=[&] { assert(!build() && cmd==untouched); };
    capture.owner.adapter=peer; reject(); capture.owner=owner;
    src.space.adapter=peer; reject(); src.space=active;
    dst.space.adapter=peer; reject(); dst.space=active;
    ++dst.space.generation; reject(); dst.space=active;
    cmd.fill(0); // include the client's trailing NOP
    assert(build()==words && cmd==reference);
    return cmd;
}

static void replay(const Command &ib,const uint8_t *from,uint8_t *to)
{
    assert(ib==reference);
    const auto read=ib[3]|(uint64_t(ib[4])<<32);
    const auto write=ib[5]|(uint64_t(ib[6])<<32);
    std::memcpy(to+(write-(va+XTX_SIZE)),from+(read-va),ib[1]+1);
}

extern "C" void deliver(const uint32_t *wordsIn,const uint8_t *src,uint8_t *dst,
                        uint32_t seed)
{
    Command ib;
    std::memcpy(ib.data(),wordsIn,ib.size()*sizeof(uint32_t));
    assert(ib==planned[1] && ib==planned[0]);
    Buffer apuSrc,apuDst;
    const uint32_t other=seed^0x92ac5d7bu;
    xtx_seed(apuSrc.data(),apuDst.data(),other);
    assert(std::memcmp(apuSrc.data()+XTX_GUARD,src+XTX_GUARD,XTX_BYTES));
    // Both queues have the same virtual layout. Vary only which private
    // buffers actually participate. A clean XTX readback can miss a lost APU job.
    if (mode!=MissingXtx)
        replay(ib,(mode==WrongSource || mode==Exchange)?apuSrc.data():src,
               mode==WrongDestination?apuDst.data():dst);
    if (mode!=WrongDestination && mode!=MissingApu)
        replay(planned[0],mode==Exchange?src:apuSrc.data(),apuDst.data());
    const bool apuOk=mode==Both || mode==WrongSource || mode==MissingXtx;
    assert((xtx_verify(apuSrc.data(),apuDst.data(),other)==0)==apuOk);
    if (mode==MissingApu) assert(!xtx_check(apuSrc.data(),apuDst.data(),other,0));
    if (mode==MissingXtx || mode==WrongDestination) assert(!xtx_check(src,dst,seed,0));
}

int main(int argc,char **argv)
{
    assert(argc==3);
    planned[0]=plan(false,argv[1]);
    planned[1]=plan(true,argv[2]);
    for (auto route:{Both,WrongSource,WrongDestination,Exchange,MissingXtx,MissingApu}) {
        mode=route;
        exercise_client(0x12597631u+route,route==Both || route==MissingApu);
    }
    std::puts("Host SDMA replay: both planners matched the client, five delivery faults detected");
}
