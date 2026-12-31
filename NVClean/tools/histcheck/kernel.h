/* kernel.h: the parts of the kernel that src/kext/persist.cpp uses, on the build machine; run.sh makes the header names it includes point here.
 * Files are in memory (histcheck.cpp). As in xnu, vnode_open() ignores O_TRUNC: only open(2) cuts a file (seen on macOS 27.3, 2026-12-31).
 * SPDX-License-Identifier: MIT */
#pragma once
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <errno.h>
#include <sys/types.h>

enum { FREAD = 1, FWRITE = 2, K_O_CREAT = 0x200, K_O_TRUNC = 0x400, F_FULLFSYNC = 51, IO_SYNC = 1 };
#undef O_CREAT
#undef O_TRUNC
#define O_CREAT K_O_CREAT
#define O_TRUNC K_O_TRUNC
#define NSEC_PER_MSEC 1000000ull
#define CAST_USER_ADDR_T(p) ((uintptr_t)(p))
#define IOMallocZero(n) calloc(1, n)
#define IOFree(p, n) free(p)

typedef struct IOLock *thread_t, *proc_t;
typedef struct vfs_context *vfs_context_t;
struct IOLock;
struct IOSimpleLock;
struct IOService { void setProperty(const char *, const char *) {} };
IOLock *IOLockAlloc();
IOSimpleLock *IOSimpleLockAlloc();
static inline void IOLockLock(IOLock *) {}
static inline void IOLockUnlock(IOLock *) {}
static inline void IOLockWakeup(IOLock *, void *, bool) {}
static inline int IOLockSleep(IOLock *, void *, int) { abort(); }
static inline int IOLockSleepDeadline(IOLock *, void *, uint64_t, int) { abort(); }
static inline void IOSimpleLockLock(IOSimpleLock *) {}
static inline void IOSimpleLockUnlock(IOSimpleLock *) {}
static inline void IOSleep(unsigned) {}
static inline void clock_interval_to_deadline(uint32_t, uint64_t, uint64_t *) {}
static inline void nanoseconds_to_absolutetime(uint64_t, uint64_t *) {}
static inline thread_t current_thread() { return (thread_t)1; }
static inline int ml_get_interrupts_enabled() { return 1; }
static inline int ml_at_interrupt_context() { return 0; }
enum { THREAD_UNINT, THREAD_TIMED_OUT };
static inline uint32_t OSKextGetCurrentLoadTag() { return 0; }
static inline void OSKextRetainKextWithLoadTag(uint32_t) {}
static inline void OSKextReleaseKextWithLoadTag(uint32_t) {}
static inline proc_t proc_self() { return nullptr; }
static inline void proc_rele(proc_t) {}

struct File;
typedef File *vnode_t;
struct vnode_attr { uint64_t va_active; off_t va_data_size; uint32_t va_fsid; uint64_t va_fileid; };
#define VATTR_INIT(a) memset(a, 0, sizeof(*(a)))
#define VATTR_SET(a, f, x) ((a)->f = (x), (a)->va_active = 1)
#define VATTR_WANTED(a, f) ((void)0)
struct Uio { bool write; off_t at; char *p; size_t left; };
typedef Uio *uio_t;
enum { UIO_SYSSPACE, UIO_READ, UIO_WRITE };
int vnode_open(const char *path, int flags, int mode, int, vnode_t *v, vfs_context_t);
int vnode_close(vnode_t v, int, vfs_context_t);
int vnode_isreg(vnode_t v);
uint32_t vnode_vid(vnode_t v);
int vnode_getwithvid(vnode_t v, uint32_t vid);
int vnode_put(vnode_t v);
int vnode_getattr(vnode_t v, vnode_attr *a, vfs_context_t);
int vnode_setattr(vnode_t v, vnode_attr *a, vfs_context_t);
uio_t uio_create(int, off_t at, int, int how);
void uio_addiov(uio_t u, uintptr_t p, size_t n);
size_t uio_resid(uio_t u);
void uio_free(uio_t u);
int VNOP_READ(vnode_t v, uio_t u, int, vfs_context_t);
int VNOP_WRITE(vnode_t v, uio_t u, int, vfs_context_t);
int VNOP_IOCTL(vnode_t v, int, void *, int, vfs_context_t);
vfs_context_t vfs_context_create(vfs_context_t);
void vfs_context_rele(vfs_context_t);
