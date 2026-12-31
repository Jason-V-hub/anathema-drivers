/* SPDX-License-Identifier: MIT */
#ifndef ANATHEMA_XTX_C8_BRIDGE_H
#define ANATHEMA_XTX_C8_BRIDGE_H

#include "xtx_fw_files.h"
#ifdef __cplusplus
extern "C" {
#endif
#include "xb.h"

/* One zero-initialized, stationary object per provider. Init and fini require
 * exclusive access. Keep the object, ops and callbacks alive through fini.
 * All calls are from sleepable contexts. There is no embedded fallback. */
struct xtx_c8_extra {
    struct xtx_c8_extra *next;
    /* A private copy follows, unique among simultaneous borrows. */
};
struct xtx_c8_bridge {
    struct xtx_files files;
    void *lock;
    const void *direct[XTX_C8_COUNT];
    struct xtx_c8_extra *extra[XTX_C8_COUNT];
};

static inline int xtx_c8_bridge_init(struct xtx_c8_bridge *b)
{
    if (!b || b->lock) return -1;
    b->lock = xb_spin_new();
    return b->lock ? 0 : -1;
}

static inline int xtx_c8_bridge_load_until(struct xtx_c8_bridge *b, const struct xtx_files_ops *ops,
                                            xtx_files_cancel_fn cancel)
{
    if (!b || !b->lock) return XTX_FILES_BAD_CALL;
    if (__atomic_load_n(&b->files.lost, __ATOMIC_SEQ_CST)) return XTX_FILES_BUSY;
    return xtx_files_load_until(&b->files, ops, cancel);
}

static inline int xtx_c8_bridge_load(struct xtx_c8_bridge *b, const struct xtx_files_ops *ops)
{
    return xtx_c8_bridge_load_until(b, ops, NULL);
}

static inline int xtx_c8_bridge_unload(struct xtx_c8_bridge *b)
{
    return b && b->lock ? xtx_files_unload(&b->files) : XTX_FILES_BAD_CALL;
}

static inline int xtx_c8_bridge_fini(struct xtx_c8_bridge *b)
{
    int rc = xtx_c8_bridge_unload(b);
    if (rc == XTX_FILES_OK) {
        xb_spin_free(b->lock);
        b->lock = NULL;
    }
    return rc;
}

/* Only immutable metadata until xtx_files_get holds a reference. firmware_put
 * supplies a separate copy of the name, so compare its contents. */
static inline size_t xtx_c8_bridge_index(const char *name)
{
    if (name)
        for (size_t i = 0; i < XTX_C8_COUNT; ++i)
            if (!strcmp(name, xtx_c8_pins[i].name)) return i;
    return XTX_C8_COUNT;
}

static inline int xtx_c8_bridge_count(struct xtx_c8_bridge *b)
{
    const void *p;
    size_t n;
    if (!b || !b->lock || xtx_files_get(&b->files, xtx_c8_pins[0].name, &p, &n))
        return 0;
    xtx_files_put(&b->files);
    return XTX_C8_COUNT;
}

static inline size_t xtx_c8_extra_bytes(size_t n)
{
    if (n > SIZE_MAX - sizeof(struct xtx_c8_extra)) return 0;
    return sizeof(struct xtx_c8_extra) + n;
}

static inline int xtx_c8_bridge_lookup(struct xtx_c8_bridge *b, const char *name,
                                        const void **data, size_t *size)
{
    if (data) *data = NULL;
    if (size) *size = 0;
    if (!b || !b->lock || !data || !size) return -1;
    size_t i = xtx_c8_bridge_index(name);
    const void *p;
    size_t n;
    if (i == XTX_C8_COUNT || xtx_files_get(&b->files, name, &p, &n)) return -1;

    /* Keep the provider reference through release, even for a copy. No
     * allocator, free, file operation or payload copy under the spin lock. */
    unsigned long irq = xb_spin_lock(b->lock);
    if (!b->direct[i]) {
        b->direct[i] = p;
        xb_spin_unlock(b->lock, irq);
    } else {
        xb_spin_unlock(b->lock, irq);
        struct xtx_c8_extra *x = NULL;
        size_t bytes = xtx_c8_extra_bytes(n);
        if (bytes) x = (struct xtx_c8_extra *)xb_alloc(bytes, 0);
        if (!x) {
            xtx_files_put(&b->files);
            return -1;
        }
        memcpy(x + 1, p, n);
        p = x + 1;
        irq = xb_spin_lock(b->lock);
        x->next = b->extra[i];
        b->extra[i] = x;
        xb_spin_unlock(b->lock, irq);
    }
    *data = p;
    *size = n;
    return 0;
}

/* Invalid tuples never spend a reference. Match without dereferencing data.
 * XB has no generation token. The caller must never replay a stale tuple
 * after the same address is issued again. */
static inline int xtx_c8_bridge_release(struct xtx_c8_bridge *b, const char *name,
                                         const void *data, size_t size)
{
    if (!b || !b->lock || !data) return -1;
    size_t i = xtx_c8_bridge_index(name);
    if (i == XTX_C8_COUNT || size != xtx_c8_pins[i].size) return -1;
    unsigned long irq = xb_spin_lock(b->lock);
    struct xtx_c8_extra *x = NULL;
    if (b->direct[i] == data) {
        b->direct[i] = NULL;
    } else {
        struct xtx_c8_extra **link = &b->extra[i];
        while (*link && (const void *)(*link + 1) != data) link = &(*link)->next;
        x = *link;
        if (x) *link = x->next;
        else {
            xb_spin_unlock(b->lock, irq);
            return -1;
        }
    }
    xb_spin_unlock(b->lock, irq);
    if (x) xb_free(x, sizeof(*x) + size);
    xtx_files_put(&b->files);
    return 0;
}

#ifdef __cplusplus
}
#endif
#endif
