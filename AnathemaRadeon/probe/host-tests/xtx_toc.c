// SPDX-License-Identifier: MIT
// CPU-only replay of a single in-place PSP LOAD_TOC reply, no device access.
// Offsets checked against AMD's MIT psp_gfx_if.h. A caller needs separate
// evidence of ownership, cache visibility and an uninterrupted reset epoch.
#include "xtx_toc_replay.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    uint8_t cmd[1024] = {0};
    // Synthetic reply using the local C8 TOC length and Fedora's observed
    // TMR reservation. Neither is a promise about a future guest transaction.
    uint32_t bytes = 0;
    const uint32_t requested = 0x1300000;
    rp_xtx_put32(cmd + 8, 0x20);
    rp_xtx_put32(cmd + 36, 2304);
    rp_xtx_put32(cmd + 880, requested);
    assert(!toc_reply(cmd,sizeof cmd,2304,1,0,1,requested,&bytes) && bytes==requested);
#define REJECT(n,t,f,a,b,r) do { bytes=42; \
    assert(toc_reply(cmd,n,t,f,a,b,r,&bytes) && !bytes); } while (0)
    REJECT(1023,2304,1,0,1,requested);
    REJECT(1024,2303,1,0,1,requested);
    REJECT(1024,2304,1,1,1,requested);
    REJECT(1024,2304,1,0,0,requested);
    REJECT(1024,2304,1,0,17,requested);
    REJECT(1024,2304,0,1,0,requested);
    REJECT(1024,2304,1,0,1,requested-1);
    const unsigned offset[] = {8,12,16,20,24,36,864,880};
    for (unsigned n=0;n<sizeof(offset)/sizeof(offset[0]);++n) {
        uint32_t saved=rp_xtx_le32(cmd+offset[n]);
        rp_xtx_put32(cmd+offset[n],UINT32_MAX);
        REJECT(1024,2304,1,0,1,UINT64_MAX);
        rp_xtx_put32(cmd+offset[n],saved);
    }
    rp_xtx_put32(cmd+880,0);
    REJECT(1024,2304,1,0,1,requested);
    static uint8_t sos[256+2304], smu[256+261632];
    rp_xtx_put32(sos,sizeof sos); rp_xtx_put32(sos+4,36); rp_xtx_put32(sos+8,2);
    rp_xtx_put32(sos+12,13); rp_xtx_put32(sos+20,2304); rp_xtx_put32(sos+24,256);
    rp_xtx_put32(sos+32,1); rp_xtx_put32(sos+36,4); rp_xtx_put32(sos+48,2304);
    rp_xtx_put32(smu,sizeof smu); rp_xtx_put32(smu+4,44); rp_xtx_put32(smu+8,0x10002);
    rp_xtx_put32(smu+12,13); rp_xtx_put32(smu+16,0x4e8700); rp_xtx_put32(smu+20,261632);
    rp_xtx_put32(smu+24,256); rp_xtx_put32(smu+40,sizeof smu);
    check_transition(sos,sizeof sos,smu,sizeof smu);
    const uint64_t base = 0x8000000000ULL;
    const struct replay_buffers b = {base,32u<<20,base+(1u<<20),base,base+4096,base+8192,base+(2u<<20)};
    struct rp_xtx_smu_plan result;
    rp_xtx_put64(cmd+28,b.image); rp_xtx_put32(cmd+880,requested);
#define STEP() replay_smu(sos,sizeof sos,smu,sizeof smu,cmd,sizeof cmd,0,1,&b,&result)
    assert(!STEP());
    rp_xtx_put32(sos+36,3); // structurally valid but no TOC
    assert(STEP());
    rp_xtx_put32(sos+36,4); rp_xtx_put32(sos+44,1); // displaced descriptor
    assert(STEP());
    rp_xtx_put32(sos+44,0); rp_xtx_put32(smu+16,0x4e8800);
    assert(STEP());
    puts("Synthetic PSP LOAD_TOC reply and stale-fence checks passed");
}
