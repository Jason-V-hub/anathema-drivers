// SPDX-License-Identifier: MIT
// Simulate the failure of the page-address allocation after cache eviction.
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include "../present_pages.h"

using IOByteCount = uint64_t;
using IOReturn = int;
enum { PAGE_SIZE = 4096, kIODirectionOut = 1, kIOMemoryMapperNone = 0, kIOReturnSuccess = 0 };
#define IOLog(...) ((void)0)

struct IOMemoryDescriptor;
static IOMemoryDescriptor *pending;
static unsigned attempts, frees, binds, unbinds;
static bool failNext, gateDead;
static void *allocation;

static void *IOMallocData(size_t size)
{
    assert(pending && !allocation && size == 2 * sizeof(uint64_t));
    ++attempts;
    if (failNext) {
        failNext = false;
        return nullptr;
    }
    allocation = std::malloc(size);
    assert(allocation);
    return allocation;
}

static void IOFreeData(void *p, size_t size)
{
    assert(p && p == allocation && size == 2 * sizeof(uint64_t));
    std::free(p);
    allocation = nullptr;
    ++frees;
}

struct IOMemoryDescriptor {
    uint64_t base = 0;
    unsigned prepares = 0, completes = 0, reads = 0, retains = 0, releases = 0;
    bool bound = false;

    uint64_t getLength() const { return PAGE_SIZE + 16; }
    int prepare(int direction) {
        assert(direction == kIODirectionOut && !pending && !bound);
        assert(prepares == completes && retains == releases);
        ++prepares;
        pending = this;
        return kIOReturnSuccess;
    }
    uint64_t getPhysicalSegment(uint64_t offset, IOByteCount *run, int mapper) {
        assert(pending == this && allocation && mapper == kIOMemoryMapperNone);
        assert(offset == 0 || offset == PAGE_SIZE);
        ++reads;
        *run = offset ? 16 : PAGE_SIZE;
        return base + offset;
    }
    void retain() {
        assert(pending == this && bound && retains == releases);
        ++retains;
        pending = nullptr;
    }
    void complete(int direction) {
        assert(direction == kIODirectionOut && !bound && prepares == completes + 1);
        assert(!pending || pending == this);
        ++completes;
        pending = nullptr;
    }
    void release() {
        assert(!bound && prepares == completes && retains == releases + 1);
        ++releases;
    }
};

struct gate_call {
    enum { BIND, UNBIND } what;
    void *cookie;
    uint64_t *data;
    unsigned size;
};

static int gate_enter(gate_call *call)
{
    if (call->what == gate_call::BIND) {
        assert(pending && !pending->bound && call->size == 2 && call->data == allocation);
        assert(call->data[0] == pending->base && call->data[1] == pending->base + PAGE_SIZE);
        call->cookie = pending;
        pending->bound = true;
        ++binds;
    } else {
        auto *md = static_cast<IOMemoryDescriptor *>(call->cookie);
        assert(!pending && md && md->bound && md->retains == md->releases + 1);
        md->bound = false;
        ++unbinds;
    }
    return 0;
}

#include "present_source.inc"

int main()
{
    constexpr size_t slots = sizeof(sources) / sizeof(sources[0]);
    static_assert(slots >= 3);
    IOMemoryDescriptor md[slots + 1];
    present_source *out = nullptr;
    auto lookup = [&](size_t i) {
        out = nullptr;
        int result = present_source_for(&md[i], PAGE_SIZE - 4, 20, &out);
        assert(!pending && !allocation);
        return result;
    };

    for (size_t i = 0; i <= slots; ++i)
        md[i].base = (i + 1) * 2 * PAGE_SIZE;
    for (size_t i = 0; i < slots; ++i)
        assert(!lookup(i) && out == &sources[i] && out->md == &md[i]);
    assert(!lookup(0) && out == &sources[0]); // Slot one is now oldest.
    assert(attempts == slots && frees == slots && binds == slots && !unbinds);

    auto &old = md[1];
    auto &next = md[slots];
    failNext = true;
    assert(lookup(slots) == ENOMEM && !out && !failNext);
    assert(!sources[1].md && !sources[1].used);
    assert(!old.bound && old.completes == 1 && old.releases == 1);
    assert(!next.bound && next.prepares == 1 && next.completes == 1);
    assert(!next.reads && !next.retains && !next.releases);
    assert(attempts == slots + 1 && frees == slots && binds == slots && unbinds == 1);

    // Retry must reuse the empty slot without another unbind. A hit does no work.
    assert(!lookup(slots) && out == &sources[1] && out->md == &next);
    assert(!lookup(slots) && out == &sources[1] && out->cookie == &next);
    assert(next.bound && next.prepares == 2 && next.completes == 1);
    assert(next.reads == 2 && next.retains == 1 && !next.releases);
    assert(old.completes == 1 && old.releases == 1);
    assert(attempts == slots + 2 && frees == slots + 1 && binds == slots + 1 && unbinds == 1);
    for (size_t i = 0; i < slots; ++i) {
        if (i == 1) continue;
        assert(sources[i].md == &md[i] && md[i].bound && !md[i].completes && !md[i].releases);
    }
    std::puts("Host present cache passed eviction, allocation failure, retry and cache hit");
}
