// SPDX-License-Identifier: MIT
#pragma once
#include "../xtx_smu_plan.h"

static int toc_reply(const uint8_t *cmd, size_t n, uint32_t expected_size,
                     uint32_t expected_fence, uint32_t before, uint32_t after,
                     uint64_t available, uint32_t *size)
{
    if (!size) return -1;
    *size = 0;
    if (!cmd || n != 1024 || !expected_size || !expected_fence ||
        before == expected_fence || after != expected_fence ||
        rp_xtx_le32(cmd + 8) != 0x20 || rp_xtx_le32(cmd + 36) != expected_size ||
        rp_xtx_le32(cmd + 864)) return -1;
    // A separate response buffer must never be decoded as an in-place reply.
    for (unsigned off=12; off<28; off+=4)
        if (rp_xtx_le32(cmd + off)) return -1;
    uint32_t bytes = rp_xtx_le32(cmd + 880);
    if (!bytes || bytes == UINT32_MAX || bytes > available) return -1;
    *size = bytes;
    return 0;
}

// Offline single-frame scenario only. Addresses are synthetic MC ranges.
// Reuse the staging allocation after LOAD_TOC. Check the returned reservation
// against every full allocation before publishing the next command bytes.
struct replay_buffers {
    uint64_t base, bytes, image, command, fence, ring, tmr;
};

static int replay_smu(const uint8_t *sos, size_t nsos, const uint8_t *smu, size_t nsmu,
                      const uint8_t *reply, size_t nreply, uint32_t before, uint32_t after,
                      const struct replay_buffers *b, struct rp_xtx_smu_plan *out)
{
    struct rp_xtx_layout layout;
    struct rp_xtx_smu_plan next;
    uint32_t toc = 0, size;
    if (!b || !out || rp_xtx_layout_read(RP_XTX_SOS,sos,nsos,&layout)) return -1;
    for (uint32_t i=0; i<layout.count; ++i)
        if (layout.part[i].id == 4) toc = layout.part[i].length;
    if (toc != 2304 || toc_reply(reply,nreply,toc,1,before,after,b->bytes,&size) ||
        rp_xtx_le32(reply+28) != (uint32_t)b->image ||
        rp_xtx_le32(reply+32) != (uint32_t)(b->image >> 32) ||
        b->tmr < b->base || b->tmr - b->base > b->bytes - size ||
        rp_xtx_plan_smu(smu,nsmu,b->base,b->bytes,b->image,b->command,b->fence,b->ring,16,&next))
        return -1;
    const uint64_t start[] = {b->image,b->command,b->fence,b->ring};
    const uint32_t length[] = {1u<<20,4096,4096,65536};
    for (unsigned i=0; i<4; ++i)
        if (b->tmr < start[i]+length[i] && start[i] < b->tmr+size) return -1;
    *out = next;
    return 0;
}

#include <assert.h>
#include <string.h>
static void check_transition(const uint8_t *sos, size_t nsos, const uint8_t *smu, size_t nsmu)
{
    const uint64_t base = 0x8000000000ULL;
    const uint32_t mib = 1u<<20;
    struct replay_buffers b = {base,32*mib,base+mib,base,base+4096,base+8192,base+2*mib};
    struct rp_xtx_smu_plan out, saved;
    uint8_t reply[1024] = {0};
    rp_xtx_put32(reply+8,0x20);
    rp_xtx_put64(reply+28,b.image);
    rp_xtx_put32(reply+36,2304);
    rp_xtx_put32(reply+880,19*mib);
#define TRANSITION(old,now) replay_smu(sos,nsos,smu,nsmu,reply,sizeof reply,old,now,&b,&out)
    assert(!TRANSITION(0,1)); // TMR starts at the first byte after staging.
    assert(rp_xtx_le32(out.cmd+8)==6 && rp_xtx_le32(out.cmd+36)==261632);
    assert(rp_xtx_le32(out.frame+20)==17);
    b.tmr = base+13*mib;
    assert(!TRANSITION(0,1)); // exact end of window
    memset(&out,0xa5,sizeof out);
    saved = out;
    const uint64_t bad[] = {base-1,base,base+4096,base+8192,base+2*mib-1,
                            base+13*mib+1,UINT64_MAX};
    for (unsigned i=0; i<sizeof bad/sizeof bad[0]; ++i) {
        b.tmr=bad[i];
        assert(TRANSITION(0,1) && !memcmp(&out,&saved,sizeof out));
    }
    // Isolate each collision. A large TMR would hit several buffers at once.
    rp_xtx_put32(reply+880,4096);
    const uint64_t isolated[] = {b.command,b.fence,b.ring+65536-4096,b.image+mib-4096};
    for (unsigned i=0; i<sizeof isolated/sizeof isolated[0]; ++i) {
        b.tmr=isolated[i];
        assert(TRANSITION(0,1) && !memcmp(&out,&saved,sizeof out));
    }
    rp_xtx_put32(reply+880,19*mib);
    b.tmr=base+2*mib;
    assert(TRANSITION(1,1));
    assert(TRANSITION(0,17));
    rp_xtx_put32(reply+864,1);
    assert(TRANSITION(0,1));
    rp_xtx_put32(reply+864,0);
    reply[32] ^= 1;
    assert(TRANSITION(0,1));
    assert(!memcmp(&out,&saved,sizeof out));
#undef TRANSITION
}
