// SPDX-License-Identifier: MIT
// Candidate XNU backend for the C8 reader. No matching, register access or device activation.
// Call load from a dedicated sleepable thread with exclusive access to a stationary,
// zero-initialized Source with an initialized bridge. Stop admission, request
// cancellation, join the worker and drain loans before exclusive bridge fini.
#ifndef XTX_VNODE_H
#define XTX_VNODE_H

#if defined(KERNEL)
#include <IOKit/IOLib.h>
#include <sys/fcntl.h>
#include <sys/uio.h>
#include <sys/vnode.h>
#include <sys/vnode_if.h>
#include <sys/kauth.h>
#elif !defined(XTX_VNODE_TEST)
#error "XNU or a test fixture is required"
#endif
#include "xtx_c8_bridge.h"
#include "../../shared/fw_file.h"

namespace xtx_vnode {
struct Source {
    xtx_c8_bridge bridge;
    int stopping;
    xtx_files_ops ops;
    vfs_context_t context; // Only the loading thread uses this field.
};

static inline int root(void *)
{
    vnode_t node = vfs_rootvnode();
    if (!node) return 0;
    vnode_put(node);
    return 1;
}

static inline int failure(int error)
{
    return error == ENOENT ? XTX_OPEN_MISSING : error == ELOOP ? XTX_OPEN_LINK : XTX_OPEN_ERROR;
}

constexpr int mode = FREAD | FNONBLOCK;

// Only xtx_files_walk and xtx_files_one construct names. They check the trusted
// directory chain before reaching a leaf. Never follow links, including parents.
static inline int acquire(void *p, const char *path, int dir, void **file)
{
    *file = nullptr;
    auto context = static_cast<Source *>(p)->context;
    vnode_t first = nullptr;
    int e = vnode_lookup(path, VNODE_LOOKUP_NOFOLLOW_ANY, &first, context);
    if (e) return failure(e);
    auto type = vnode_vtype(first);
    if (type != (dir ? VDIR : VREG)) {
        vnode_put(first);
        return type == VLNK ? XTX_OPEN_LINK : XTX_OPEN_ERROR;
    }
    if (dir) {
        *file = first;
        return XTX_OPEN_OK;
    }
    // Retain the lookup iocount through the open and identity comparison.
    vnode_t opened = nullptr;
    e = vnode_open(path, mode, 0, VNODE_LOOKUP_NOFOLLOW_ANY, &opened, context);
    const bool same = !e && opened == first;
    vnode_put(first);
    if (e) return failure(e);
    if (!same) {
        vnode_close(opened, mode, context);
        return XTX_OPEN_ERROR;
    }
    *file = opened;
    return XTX_OPEN_OK;
}

static inline void release(void *p, void *f, int dir)
{
    auto v = static_cast<vnode_t>(f);
    if (dir) vnode_put(v);
    else vnode_close(v, mode, static_cast<Source *>(p)->context);
}

static inline int inspect(void *p, void *f, xtx_files_stat *out)
{
    auto v = static_cast<vnode_t>(f);
    auto type = vnode_vtype(v);
    if (type != VDIR && type != VREG) return -1;
    vnode_attr a{};
    VATTR_INIT(&a);
    VATTR_WANTED(&a, va_uid);
    VATTR_WANTED(&a, va_mode);
    VATTR_WANTED(&a, va_acl);
    if (type == VREG) {
        VATTR_WANTED(&a, va_nlink);
        VATTR_WANTED(&a, va_data_size);
        VATTR_WANTED(&a, va_fileid);
        VATTR_WANTED(&a, va_fsid);
        VATTR_WANTED(&a, va_modify_time);
        VATTR_WANTED(&a, va_change_time);
    }
    // A filesystem may change the active set. Require every original attribute.
    const auto wanted = a.va_active;
    const int e = vnode_getattr(v, &a, static_cast<Source *>(p)->context);
    const bool acl = VATTR_IS_SUPPORTED(&a, va_acl) && a.va_acl;
    if (acl) kauth_acl_free(a.va_acl);
    if (e || (wanted & a.va_supported) != wanted) return -1;
    // Conservatively refuse any ACL, including a deny-only one.
    *out = {};
    out->kind = type == VREG ? XTX_KIND_FILE : XTX_KIND_DIR;
    out->acl = acl;
    out->uid = a.va_uid;
    out->mode = a.va_mode;
    if (type == VREG) {
        out->links = a.va_nlink;
        out->size = a.va_data_size;
        out->id = a.va_fileid;
        out->volume = a.va_fsid;
        out->mtime[0] = a.va_modify_time.tv_sec;
        out->mtime[1] = a.va_modify_time.tv_nsec;
        out->ctime[0] = a.va_change_time.tv_sec;
        out->ctime[1] = a.va_change_time.tv_nsec;
    }
    return 0;
}

static inline int read_at(void *p, void *f, uint64_t offset, void *to, size_t size, size_t *got)
{
    *got = 0;
    if (offset > INT64_MAX || !size || size > INT64_MAX - offset) return -1;
    const size_t max_chunk = 1u << 20;
    const size_t request = size < max_chunk ? size : max_chunk;
    auto u = uio_create(1, static_cast<off_t>(offset), UIO_SYSSPACE, UIO_READ);
    if (!u) return -1;
    int e = uio_addiov(u, CAST_USER_ADDR_T(to), request);
    if (!e) e = VNOP_READ(static_cast<vnode_t>(f), u, 0, static_cast<Source *>(p)->context);
    if (!e) {
        const auto left = uio_resid(u);
        if (left < 0 || static_cast<size_t>(left) > request) e = -1;
        else *got = request - static_cast<size_t>(left);
    }
    uio_free(u);
    return e;
}

static inline uint64_t now(void *) { return xb_uptime_ns(); }
static inline void wait(void *, uint64_t ns) { xb_sleep_ns(ns); }
static inline void *allocate(void *, size_t n) { return xb_alloc(n, 0); }
static inline void discard(void *, void *bytes, size_t n) { xb_free(bytes, n); }
static inline int hash(void *, const void *bytes, size_t n, uint8_t digest[32])
{
    anx_fw_sha256(static_cast<const uint8_t *>(bytes), n, digest);
    return 0;
}
static inline void log(void *, const char *name, const char *what)
{
    IOLog("AnathemaRadeon C8: %s: %s\n", name, what);
}

// Stop is one-way. This callback cannot interrupt a filesystem operation.
// A racing successful publication still needs a normal unload after join.
static inline void stop(Source &source)
{
    __atomic_store_n(&source.stopping, 1, __ATOMIC_RELEASE);
}
static inline int cancelled(void *p)
{
    return __atomic_load_n(&static_cast<Source *>(p)->stopping, __ATOMIC_ACQUIRE);
}

static inline int load(Source &source)
{
    if (!source.bridge.lock) return XTX_FILES_BAD_CALL;
    const auto &files = source.bridge.files;
    if (source.context || files.state != XTX_FILES_IDLE || files.lost) return XTX_FILES_BUSY;
    if (cancelled(&source)) return XTX_FILES_CANCELLED;
    source.context = vfs_context_create(nullptr);
    if (!source.context) return XTX_FILES_MEMORY;
    source.ops = {&source, root, now, wait, acquire, inspect, read_at, release, allocate, discard, hash, log};
    const int result = xtx_c8_bridge_load_until(&source.bridge, &source.ops, cancelled);
    vfs_context_rele(source.context);
    source.context = nullptr;
    return result;
}
}
#endif
