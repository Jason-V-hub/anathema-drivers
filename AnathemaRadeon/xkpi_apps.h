/* SPDX-License-Identifier: MIT */
/* What stands between a program and the other users of the GPU (xkpi_apps.c, xkpi_sched.c): who made a buffer, how much of the machine's memory one
 * program may hold, and what happens to a program whose job never ends. */
#ifndef XKPI_APPS_H
#define XKPI_APPS_H
#include <linux/list.h>
#include <linux/spinlock.h>
#include <linux/types.h>

struct amdgpu_device;
struct amdgpu_fpriv;
struct amdgpu_job;
struct amdgpu_ring;

enum { XKPI_CTXS = 64, XKPI_LISTS = 4096, XKPI_SYNCS = 65536 };	/* of each at most, for one connection */

/* a connection, as this file needs it; part of xkpi_gate.c's client. Lives until its last buffer is gone, refs counts them */
struct xkpi_app {
	struct list_head link;		/* xkpi_apps, under its lock */
	struct amdgpu_fpriv *fpriv;	/* NULL once the connection closes */
	int refs;
	int system;			/* root or WindowServer: no limit of its own, and never locked out */
	int pid;
	int out;			/* its job hung: no work is taken any more */
	int closing;
	uint64_t born, long_at, asked;	/* xkpi_wipe.c: opened, its last long job others waited for, held back since; ns */
	uint64_t went;			/* xkpi_wipe.c: its first job since it stood back went to the units; ns */
	int shown;			/* xkpi_wipe.c: and it wasn't a long one */
	uint64_t called;		/* xkpi_wipe.c: another one stood aside for it, and it hasn't come yet; ns */
	int busy;			/* its fpriv is in use by the time-out code; xkpi_app_close waits */
	uint64_t bytes;
	int ctxs, lists, syncs;
	uint64_t jobs, ran;		/* its jobs that the graphics and compute queues finished, and how long those took; ns */
	uint64_t maps, maps_paid;	/* places its buffers are mapped at: at most so many, and how many its bytes hold already */
};

extern struct list_head xkpi_apps;
extern spinlock_t xkpi_apps_lock;
int xkpi_struck(int pid, int add);	/* how often this program's jobs hung lately; under the lock */

struct xkpi_app *xkpi_app_new(struct amdgpu_fpriv *fpriv, int pid, int system);	/* NULL: refused */
void xkpi_app_close(struct amdgpu_device *adev, struct xkpi_app *a);	/* ends its jobs; before drm_release */
void xkpi_app_gone(struct xkpi_app *a);					/* after it */
extern int xkpi_ended_left, xkpi_ended_hung;	/* xkpi_sched.c: jobs the driver ended, of closed programs and of others */
int xkpi_is_system(u32 pasid);
void xkpi_look(struct amdgpu_device *adev);	/* a job goes to a ring: does it take long while others wait? */
extern int xkpi_block_resets;			/* xkpi_block.c */
/* around every call of a program's: whose thread this is */
struct xkpi_app_call { struct list_head link; uint64_t thread; struct xkpi_app *app; };
void xkpi_app_enter(struct xkpi_app_call *c, struct xkpi_app *a);
void xkpi_app_leave(struct xkpi_app_call *c);
/* the kernel's own records of what a program does count as the program's memory */
enum { XKPI_MAP_BYTES = 128, XKPI_UMAP_BYTES = 1024 };	/* a place on the GPU (amdgpu_bo_va_mapping), one in the program (umap, IOMemoryMap) */
struct drm_amdgpu_gem_va;
int xkpi_app_only_frees(struct xkpi_app *a, const struct drm_amdgpu_gem_va *v);	/* 1: this command makes no new record, so the limit of xkpi_app_maps() is no reason to refuse it */
int xkpi_app_pay(struct xkpi_app *a, int64_t bytes);	/* negative: gives back; 0 or -ENOMEM */
int xkpi_app_maps(struct xkpi_app *a, unsigned int n);	/* before n more places on the GPU; one call at a time for each program */
int xkpi_gpu_is_lost(void);
void xkpi_end(struct amdgpu_device *adev, const char *why);	/* gives the GPU up: software draws */
struct work_struct;
void xkpi_settle(struct work_struct *w);			/* until w neither runs nor is queued */
int xkpi_ring_empty(struct amdgpu_ring *ring);
void xkpi_ring_ended(struct amdgpu_ring *ring);			/* frees its first job when that has ended */
/* xkpi_block.c */
void xkpi_flush_vmid(struct amdgpu_device *adev, uint32_t vmid, uint32_t hub, uint32_t type);
int xkpi_fault_of(struct amdgpu_ring *ring, u32 *pasid);	/* the ring stopped at something the chip refuses */
void xkpi_fault_done(struct amdgpu_ring *ring);
void xkpi_fault_call(struct amdgpu_ring *ring);			/* xkpi_sched.c: look at the ring until that is done */
int xkpi_is_out(u32 pasid);
int xkpi_ring_restart(struct amdgpu_ring *ring, u32 pasid);
int xkpi_block_reset(struct amdgpu_device *adev, struct amdgpu_job *bad, u32 pasid);
void xkpi_standing(struct amdgpu_ring *ring);
enum { XKPI_USE = 8 };
/* xkpi_wipe.c */
struct drm_sched_job;
struct drm_sched_entity;
int xkpi_wipe_init(struct amdgpu_device *adev);
struct dma_fence *xkpi_wipe_prepare(struct drm_sched_job *sj, struct drm_sched_entity *entity);
struct dma_fence *xkpi_wipe_run(struct drm_sched_job *sj);
int xkpi_shares_units(struct amdgpu_ring *ring);	/* graphics or compute, where programs' work runs */
void xkpi_wipe_unknown(struct amdgpu_ring *ring);
void xkpi_wipe_back(struct amdgpu_ring *ring);
void xkpi_wipe_made_up(struct amdgpu_ring *ring);
void xkpi_wipe_gone(u32 pasid);
int xkpi_wipe_hung(void);		/* the wipe that began last does not end */
void xkpi_wipe_note(struct amdgpu_ring *ring);
int xkpi_wipe_again(struct amdgpu_device *adev);
void xkpi_units_stand(struct amdgpu_device *adev, u64 code);	/* xkpi_block.c */
void xkpi_wipe_long(u32 pasid, u64 ms);	/* its job has run so long, and others wait */
int xkpi_apps_use(uint64_t *v);	/* connections of programs, their bytes, of the system, its bytes, closed ones with buffers left, jobs ended (left behind, hung), resets */
/* the chip's work since the start: what the queues finished, without jobs that were cut off and without the driver's own. A queue's time counts once: a job's
 * begins when the one before it has ended */
struct xkpi_work { int pid, system; uint64_t jobs, ran; };
enum { XKPI_WORKERS = 64 };
void xkpi_app_ran(u32 pasid, int compute, uint64_t ns);
int xkpi_apps_work(uint64_t *v, struct xkpi_work *w, int max);	/* v: graphics jobs, ns, compute jobs, ns. w: a line for each program that is connected; how many */
void xkpi_gate_shut(void);		/* xkpi_gate.c: no new connection, no new work */

#endif
