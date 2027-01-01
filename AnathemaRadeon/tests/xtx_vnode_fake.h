// SPDX-License-Identifier: MIT
// C++17 single-file vnode fixture for CPU tests.
#ifndef XTX_VNODE_FAKE_H
#define XTX_VNODE_FAKE_H

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>

using vnode_t = struct vnode *;
using vfs_context_t = struct vfs_context *;
using kauth_acl_t = struct kauth_acl *;
using uio_t = struct uio *;
using user_addr_t = uintptr_t;
using user_size_t = size_t;
using user_ssize_t = ssize_t;

enum vtype { VNON, VREG, VDIR, VLNK };

// Use host flags where available. Fallback values and attribute bits are local to the tests.
#ifndef FREAD
#define FREAD 0x0001
#endif
#ifndef FNONBLOCK
#define FNONBLOCK O_NONBLOCK
#endif
#define VNODE_LOOKUP_NOFOLLOW_ANY 0x0008

struct vnode_attr {
    uint64_t va_supported;
    uint64_t va_active;
    kauth_acl_t va_acl;
    uid_t va_uid;
    mode_t va_mode;
    uint64_t va_nlink;
    uint64_t va_data_size;
    uint64_t va_fileid;
    uint32_t va_fsid;
    struct timespec va_modify_time;
    struct timespec va_change_time;
};

enum : uint64_t {
    VNODE_ATTR_va_acl         = 1ULL << 0,
    VNODE_ATTR_va_uid         = 1ULL << 1,
    VNODE_ATTR_va_mode        = 1ULL << 2,
    VNODE_ATTR_va_nlink       = 1ULL << 3,
    VNODE_ATTR_va_data_size   = 1ULL << 4,
    VNODE_ATTR_va_fileid      = 1ULL << 5,
    VNODE_ATTR_va_fsid        = 1ULL << 6,
    VNODE_ATTR_va_modify_time = 1ULL << 7,
    VNODE_ATTR_va_change_time = 1ULL << 8
};

// The reader requests fields in va_active. The mock reports what it returned in va_supported.
#define VATTR_BIT(field)               VNODE_ATTR_ ## field
#define VATTR_INIT(vap)                (*(vap) = vnode_attr{})
#define VATTR_WANTED(vap, field)       ((vap)->va_active |= VATTR_BIT(field))
#define VATTR_IS_SUPPORTED(vap, field) (((vap)->va_supported & VATTR_BIT(field)) != 0)

enum { UIO_SYSSPACE = 2, UIO_READ = 0 };
#define CAST_USER_ADDR_T(ptr) reinterpret_cast<user_addr_t>(ptr)

#include <algorithm>
#include <cassert>
#include <cstring>
#include <optional>
#include <string_view>

struct vnode { vtype type; int lookup_error = 0; };
struct vfs_context {};
struct kauth_acl {};
struct uio { size_t offset; uint8_t *to; user_ssize_t resid; };

struct xtx_vnode_fixture {
    const uint8_t *bytes = nullptr; // borrowed
    size_t size = 0, max_read = SIZE_MAX;
    uint64_t stat_size = 0;
    std::string_view dir_path = "/Library/Application Support/Anathema/Firmware/amdgpu";
    vnode dir{VDIR}, file{VREG}, replacement{VREG};
    bool swap_on_open = false, has_acl = false, dir_acl = false;
    uid_t uid = 0;
    mode_t file_mode = 0644, dir_mode = 0755;
    unsigned links = 1;
    enum { unchanged, mtime, ctime, fileid, volume } change = unchanged;
    uint64_t unsupported = 0, dir_unsupported = 0;
    bool fail_context = false, no_root = false, fail_uio = false;
    int open_error = 0, stat_error = 0, addiov_error = 0, read_error = 0;
    std::optional<user_ssize_t> bad_resid;

    int file_stats = 0, acl_frees = 0, dir_stat_error = 0, reads = 0;
    void (*on_read)() = nullptr;
    size_t longest = 0;
    int lookups = 0, opens = 0, uios = 0, acls = 0, contexts = 0;

    bool clean() const { return !lookups && !opens && !uios && !acls && !contexts; }

    void reset(const void *data = nullptr, size_t length = 0)
    {
        assert(clean());
        *this = {};
        bytes = static_cast<const uint8_t *>(data);
        size = stat_size = length;
    }

    // The directory walk visits each component prefix. Other paths name the one file.
    bool is_dir(std::string_view path) const
    {
        return path == "/" || path == dir_path ||
               (path.size() < dir_path.size() && dir_path[path.size()] == '/' &&
                dir_path.substr(0, path.size()) == path);
    }
};

inline xtx_vnode_fixture xtx_fake;

inline vfs_context_t vfs_context_create(vfs_context_t)
{
    if (xtx_fake.fail_context) return nullptr;
    ++xtx_fake.contexts;
    return new vfs_context;
}

inline int vfs_context_rele(vfs_context_t context)
{
    assert(context && xtx_fake.contexts > 0);
    --xtx_fake.contexts;
    delete context;
    return 0;
}

inline vnode_t vfs_rootvnode()
{
    if (xtx_fake.no_root) return nullptr;
    ++xtx_fake.lookups;
    return &xtx_fake.dir;
}
inline vtype vnode_vtype(vnode_t node) { return node->type; }

inline int vnode_lookup(const char *path, [[maybe_unused]] int flags, vnode_t *out, vfs_context_t)
{
    assert(flags == VNODE_LOOKUP_NOFOLLOW_ANY);
    auto &f = xtx_fake;
    auto &node = f.is_dir(path) ? f.dir : f.file;
    if (node.lookup_error) return node.lookup_error;
    *out = &node;
    ++f.lookups;
    return 0;
}

inline int vnode_put([[maybe_unused]] vnode_t node)
{
    assert(xtx_fake.lookups > 0 && (node == &xtx_fake.dir || node == &xtx_fake.file));
    --xtx_fake.lookups;
    return 0;
}

inline int vnode_open([[maybe_unused]] const char *path, [[maybe_unused]] int fmode, int, [[maybe_unused]] int flags,
                      vnode_t *out, vfs_context_t)
{
    assert(fmode == (FREAD | FNONBLOCK));
    assert(flags == VNODE_LOOKUP_NOFOLLOW_ANY);
    auto &f = xtx_fake;
    assert(f.lookups == 1 && f.file.type == VREG);
    assert(std::string_view(path).substr(0, f.dir_path.size()) == f.dir_path);
    assert(std::string_view(path).substr(f.dir_path.size()) ==
           (f.file_stats ? "/smu_13_0_0.bin" : "/sdma_6_0_0.bin"));
    if (f.open_error) return f.open_error;
    *out = f.swap_on_open ? &f.replacement : &f.file;
    ++f.opens;
    return 0;
}

inline int vnode_close([[maybe_unused]] vnode_t node, [[maybe_unused]] int flags, vfs_context_t)
{
    assert(flags == (FREAD | FNONBLOCK));
    assert(xtx_fake.opens > 0 && node == (xtx_fake.swap_on_open ? &xtx_fake.replacement : &xtx_fake.file));
    --xtx_fake.opens;
    return 0;
}

inline int vnode_getattr(vnode_t node, vnode_attr *a, vfs_context_t)
{
    auto &f = xtx_fake;
    const bool dir = node == &f.dir;
    if (dir ? f.dir_stat_error : f.stat_error) return EIO;
    const auto active = a->va_active;
    VATTR_INIT(a);
    a->va_active = active;
    a->va_supported = active & ~(dir ? f.dir_unsupported : f.unsupported);
    a->va_mode = dir ? f.dir_mode : f.file_mode;
    if (!dir) a->va_uid = f.uid;
    a->va_nlink = f.links;
    a->va_fsid = 1;
    a->va_fileid = dir ? 1 : node == &f.file ? 2 : 3;
    if (!dir) {
        a->va_data_size = f.stat_size;
        if (++f.file_stats == 2) {
            if (f.change == f.mtime) ++a->va_modify_time.tv_nsec;
            if (f.change == f.ctime) ++a->va_change_time.tv_nsec;
            if (f.change == f.fileid) ++a->va_fileid;
            if (f.change == f.volume) ++a->va_fsid;
        }
    }
    if ((dir ? f.dir_acl : f.has_acl) && VATTR_IS_SUPPORTED(a, va_acl)) {
        a->va_acl = new kauth_acl;
        ++f.acls;
    }
    return 0;
}

inline void kauth_acl_free(kauth_acl_t acl)
{
    assert(acl && xtx_fake.acls > 0);
    --xtx_fake.acls;
    ++xtx_fake.acl_frees;
    delete acl;
}

inline uio_t uio_create(int count, off_t offset, int space, int direction)
{
    if (xtx_fake.fail_uio || count != 1 || offset < 0 || space != UIO_SYSSPACE || direction != UIO_READ)
        return nullptr;
    ++xtx_fake.uios;
    return new uio{static_cast<size_t>(offset), nullptr, 0};
}

inline int uio_addiov(uio_t io, user_addr_t address, user_size_t length)
{
    if (xtx_fake.addiov_error) return xtx_fake.addiov_error;
    xtx_fake.longest = std::max(xtx_fake.longest, length);
    io->to = reinterpret_cast<uint8_t *>(address);
    io->resid = static_cast<user_ssize_t>(length);
    return 0;
}

inline user_ssize_t uio_resid(uio_t io) { return io->resid; }

inline void uio_free(uio_t io)
{
    assert(io && xtx_fake.uios > 0);
    --xtx_fake.uios;
    delete io;
}

inline int VNOP_READ(vnode_t, uio_t io, int, vfs_context_t)
{
    auto &f = xtx_fake;
    ++f.reads;
    if (f.on_read) f.on_read();
    if (f.read_error) return f.read_error;
    if (io->offset < f.size && io->resid > 0) {
        const size_t n = std::min({f.size - io->offset, f.max_read, static_cast<size_t>(io->resid)});
        std::memcpy(io->to, f.bytes + io->offset, n);
        io->offset += n;
        io->to += n;
        io->resid -= n;
    }
    if (f.bad_resid) io->resid = *f.bad_resid;
    return 0;
}

#endif // XTX_VNODE_FAKE_H
