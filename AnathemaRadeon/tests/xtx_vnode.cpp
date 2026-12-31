// SPDX-License-Identifier: MIT
// Synthetic SDMA and SMU entries. A failed second entry must undo the first.
#include "xtx_vnode_fake.h"
#include "../probe/xtx_fw_intake.h"
#include <cstdio>
#include <cstdlib>
#include <vector>

#define XTX_C8_PINS_H
static uint8_t bytes[96];
static xtx_fw_pin xtx_c8_pins[] = {
    {"amdgpu/sdma_6_0_0.bin", sizeof bytes, {}},
    {"amdgpu/smu_13_0_0.bin", sizeof bytes, {}}
};
static void IOLog(const char *, ...) {}
#define XTX_VNODE_TEST
#include "../xb/xtx_vnode.h"

const char anx_fw_dir[] = "";
const anx_fw_pin anx_fw_pins[] = {{}};
static int live, allocations, fail_at, refusals;
static uint64_t elapsed;
static xtx_vnode::Source source{};
static bool spin, cancel_sleep;
extern "C" void *xb_spin_new() { return &spin; }
extern "C" void xb_spin_free(void *p) { assert(p == &spin && !spin); }
extern "C" unsigned long xb_spin_lock(void *p)
{
    assert(p == &spin && !spin);
    spin = true;
    return 1;
}
extern "C" void xb_spin_unlock(void *p, unsigned long irq)
{
    assert(p == &spin && spin && irq == 1);
    spin = false;
}

extern "C" uint64_t xb_uptime_ns() { return elapsed; }
extern "C" void xb_sleep_ns(uint64_t ns)
{
    assert(!spin);
    elapsed += ns;
    if (cancel_sleep) xtx_vnode::stop(source);
}
extern "C" void *xb_alloc(size_t n, int)
{
    assert(!spin);
    if (++allocations == fail_at) return nullptr;
    ++live;
    return std::malloc(n);
}
extern "C" void xb_free(void *p, size_t n)
{
    assert(!spin && live > 0 && p && (n == sizeof bytes || n == sizeof bytes + sizeof(xtx_c8_extra)));
    --live;
    std::free(p);
}

static void reset()
{
    assert(!live && !source.context && !source.bridge.files.state);
    xtx_fake.reset(bytes, sizeof bytes);
    allocations = fail_at = 0;
    elapsed = 0;
    cancel_sleep = false;
    if (source.bridge.lock) assert(!xtx_c8_bridge_fini(&source.bridge));
    source = {};
    assert(!xtx_c8_bridge_init(&source.bridge));
}

static void refuse(int expected)
{
    const int why = xtx_vnode::load(source);
    if (why != expected) std::fprintf(stderr, "case %d: %s instead of %s\n", refusals, xtx_files_text(why), xtx_files_text(expected));
    assert(why == expected && !xtx_files_ready(&source.bridge.files));
    assert(xtx_fake.clean() && !live && !source.context);
    for (auto &slot : source.bridge.files.set.slot) assert(!slot.data);
    ++refusals;
}

int main()
{
    // Two adjacent thread images in the SDMA test header.
    bytes[0] = sizeof bytes; bytes[4] = 64; bytes[8] = 2; bytes[12] = 6;
    bytes[20] = 32; bytes[24] = 64; bytes[36] = 12; bytes[48] = 76; bytes[52] = 20;
    for (auto &pin : xtx_c8_pins) anx_fw_sha256(bytes, sizeof bytes, pin.sha256);
    auto &f = xtx_fake;
    assert(xtx_vnode::load(source) == XTX_FILES_BAD_CALL);
    reset(); xtx_vnode::stop(source); refuse(XTX_FILES_CANCELLED);
    reset(); f.no_root = cancel_sleep = true; refuse(XTX_FILES_CANCELLED);
    assert(elapsed == XTX_FILES_POLL_NS);
    reset(); f.on_read = []{ xtx_vnode::stop(source); }; refuse(XTX_FILES_CANCELLED);
    assert(f.file_stats == 2);
    reset(); f.on_read = []{ if (xtx_fake.file_stats == 3) xtx_vnode::stop(source); };
    refuse(XTX_FILES_CANCELLED);
    assert(f.file_stats == 4);
    reset(); f.fail_context = true; refuse(XTX_FILES_MEMORY);
    reset(); f.no_root = true; refuse(XTX_FILES_NO_ROOT);
    assert(elapsed == XTX_FILES_LIMIT_NS);
    reset(); f.dir.lookup_error = ENOENT; refuse(XTX_FILES_NO_DIR);
    assert(elapsed == XTX_FILES_LIMIT_NS);
    reset(); f.dir.lookup_error = ELOOP; refuse(XTX_FILES_LINK);
    reset(); f.dir.type = VREG; refuse(XTX_FILES_OPEN);
    reset(); f.file.type = VNON; refuse(XTX_FILES_OPEN);
    reset(); f.file.type = VLNK; refuse(XTX_FILES_LINK);
    reset(); f.file.lookup_error = ENOENT; refuse(XTX_FILES_NO_FILE);
    assert(!elapsed);
    reset(); f.open_error = ELOOP; refuse(XTX_FILES_LINK);
    reset(); f.open_error = EIO; refuse(XTX_FILES_OPEN);
    reset(); f.swap_on_open = true; refuse(XTX_FILES_OPEN);
    assert(!f.file_stats);
    reset(); f.stat_error = EIO; refuse(XTX_FILES_STAT);
    reset(); f.has_acl = true; refuse(XTX_FILES_ACL); assert(f.acl_frees == 1);
    reset(); f.has_acl = true; f.unsupported = VNODE_ATTR_va_uid; refuse(XTX_FILES_STAT);
    assert(f.acl_frees == 1);
    for (uint64_t bit = 1; bit <= VNODE_ATTR_va_change_time; bit <<= 1) {
        reset(); f.unsupported = bit; refuse(XTX_FILES_STAT);
    }
    for (auto bit : {VNODE_ATTR_va_uid, VNODE_ATTR_va_mode, VNODE_ATTR_va_acl}) {
        reset(); f.dir_unsupported = bit; refuse(XTX_FILES_STAT); assert(!f.file_stats);
    }
    reset(); f.stat_size--; refuse(XTX_FILES_SIZE);
    for (auto change : {f.mtime, f.ctime, f.fileid, f.volume}) {
        reset(); f.change = change; refuse(XTX_FILES_CHANGED);
    }
    reset(); f.dir_acl = true; refuse(XTX_FILES_ACL); assert(f.acl_frees == 1);
    reset(); f.dir_stat_error = EIO; refuse(XTX_FILES_STAT);
    reset(); f.dir_mode = 0775; refuse(XTX_FILES_MODE);
    reset(); f.file_mode = 0664; refuse(XTX_FILES_MODE);
    reset(); f.uid = 501; refuse(XTX_FILES_OWNER);
    reset(); f.links = 2; refuse(XTX_FILES_NAMES);
    reset(); f.fail_uio = true; refuse(XTX_FILES_READ);
    reset(); f.addiov_error = EIO; refuse(XTX_FILES_READ);
    reset(); f.read_error = EIO; refuse(XTX_FILES_READ);
    reset(); f.bad_resid = -1; refuse(XTX_FILES_READ);
    reset(); f.bad_resid = sizeof bytes + 1; refuse(XTX_FILES_READ);
    reset(); f.size--; refuse(XTX_FILES_SHORT);
    uint8_t extra[sizeof bytes + 1]{};
    reset(); f.bytes = extra; f.size++; refuse(XTX_FILES_LONG);
    for (int i = 1; i <= 4; ++i) {
        reset(); fail_at = i; refuse(XTX_FILES_MEMORY);
    }
    reset(); xtx_c8_pins[1].sha256[0] ^= 1; refuse(XTX_FILES_HASH);
    xtx_c8_pins[1].sha256[0] ^= 1;
    reset(); f.max_read = 7;
    assert(xtx_vnode::load(source) == XTX_FILES_OK);
    assert(xtx_fake.clean() && !source.context && f.file_stats == 4 && live == 2);
    assert(xtx_vnode::load(source) == XTX_FILES_BUSY);
    const void *data = nullptr;
    size_t size = 0;
    const char *name = xtx_c8_pins[0].name;
    assert(xtx_c8_bridge_count(&source.bridge) == 2);
    assert(!xtx_c8_bridge_lookup(&source.bridge, name, &data, &size));
    assert(size == sizeof bytes && data != bytes && !std::memcmp(bytes, data, size));
    const void *other = nullptr;
    size_t length = 0;
    assert(!xtx_c8_bridge_lookup(&source.bridge, name, &other, &length));
    assert(data != other && length == size && !std::memcmp(other, data, size));
    xtx_vnode::stop(source);
    assert(xtx_c8_bridge_unload(&source.bridge) == XTX_FILES_BUSY);
    assert(xtx_c8_bridge_release(&source.bridge, name, data, size - 1) != 0);
    assert(!xtx_c8_bridge_release(&source.bridge, name, data, size));
    assert(xtx_c8_bridge_fini(&source.bridge) == XTX_FILES_BUSY);
    assert(!xtx_c8_bridge_release(&source.bridge, name, other, length));
    assert(!xtx_c8_bridge_fini(&source.bridge));
    assert(!live && !spin && xtx_fake.clean());
    // The low-level reader must split a request and distinguish EOF from a short read.
    std::vector<uint8_t> image((1u << 20) + 7, 0x55), copy(image.size());
    image.back() = 0xca;
    f.reset(image.data(), image.size());
    source.context = vfs_context_create(nullptr);
    assert(!xtx_files_read(&source.ops, &f.file, copy.data(), copy.size()));
    assert(f.longest == 1u << 20 && f.reads == 3 && image == copy);
    size_t got = 1;
    assert(xtx_vnode::read_at(&source, &f.file, INT64_MAX, copy.data(), 2, &got) && !got);
    assert(f.reads == 3);
    vfs_context_rele(source.context);
    source.context = nullptr;
    assert(f.clean());
    std::printf("XTX vnode mock: %d refusals, short reads, borrow and unload passed\n", refusals);
}
