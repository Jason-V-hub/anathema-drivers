/* SPDX-License-Identifier: MIT */
/* Real close, scan and pending-job selection with a virtual clock.
 * Model the calls and job visibility. No interrupts or real workqueue. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

typedef unsigned u32;
enum { AMDGPU_RING_TYPE_GFX, AMDGPU_RING_TYPE_COMPUTE };
struct work_struct { int unused; };
struct fence { int finished; };
struct drm_sched_job {
	struct drm_sched_job *next;
	struct fence *s_fence;
	u32 pasid;
};
struct ops { int type; };
struct amdgpu_ring {
	int no_scheduler;
	struct ops *funcs;
	struct { int ready; struct drm_sched_job *pending_list; } sched;
};
struct amdgpu_device { int num_rings; struct amdgpu_ring *rings[2]; };
struct priv { struct { u32 pasid; } vm; };
struct xkpi_app { struct priv *fpriv; int pid, closing, out; };

#define list_first_entry_or_null(p, type, member) (*(p))
#define list_for_each_entry(j, p, member) for ((j) = *(p); (j); (j) = (j)->next)
#define list_for_each_entry_continue(j, p, member) for ((j) = (j)->next; (j); (j) = (j)->next)
#define to_amdgpu_job(j) (j)
#define dma_fence_is_signaled(p) (*(p))
#define spin_lock(p) ((void)0)
#define spin_unlock(p) ((void)0)
#define spin_lock_irqsave(p, f) ((f) = 0)
#define spin_unlock_irqrestore(p, f) ((void)(f))
#define xkpi_fault_of(r, by) ((void)(by), 0)
#define at_its_end(r) 0
#define xkpi_fault_done(r) assert(0)
#define settle(w) ((void)0)
#define mark_guilty(p) assert(app.closing)
#define msecs_to_jiffies(ms) (ms)
#define let_go(a) 1
#define describe(dev, pasid) (++expired)

static struct amdgpu_device *the_dev;
static struct xkpi_app app;
static struct work_struct kill_work;
static int lost, now, due, scans_done, calls, expired, removed_at, lose_at, requested;
static struct drm_sched_job jobs[2][2];
static uint64_t xb_uptime_ns(void) { return (uint64_t)now * 1000000; }
static void xb_sleep_ns(uint64_t);

static int
whose(u32 pasid, int mark, int *pid, int *system)
{
	assert(!mark);
	*pid = pasid == 1 ? app.pid : 43;
	*system = 0;
	return pasid == 1 && app.closing ? 2 : 1;
}

static void
schedule_delayed_work(struct work_struct *w, int delay)
{
	assert(w == &kill_work);
	if (!delay) {
		assert(app.closing && !lost);
		assert(requested < 0 || now - requested >= 20);
		requested = now;
	}
	if (due < 0)
		due = now + delay;
}

static void
call(struct amdgpu_ring *ring)
{
	struct drm_sched_job *j = ring->sched.pending_list;

	assert(j && j->pasid == 1 && !j->s_fence->finished && app.closing && !lost);
	assert((app.out || now > 200) && now >= removed_at);
	j->s_fence->finished = 1;
	++calls;
}

#include "close_scan.inc"

static void
xb_sleep_ns(uint64_t ns)
{
	assert(ns == 1000000 && now <= 3100);
	if (due >= 0 && due <= now) {
		due = -1;
		++scans_done;
		kill_scan(&kill_work);
	}
	++now;
	if (now == lose_at)
		lost = 1;
	if (now == removed_at)
		for (int i = 0; i < 2; ++i)
			the_dev->rings[i]->sched.pending_list = jobs[i] + 1;
}

static void
trial(int remove, int finished, int loss, int out)
{
	struct priv p = { { 1 } };
	struct ops op[] = { { AMDGPU_RING_TYPE_GFX }, { AMDGPU_RING_TYPE_COMPUTE } };
	struct amdgpu_ring r[2] = { 0 };
	struct amdgpu_device dev = { 2, { r, r+1 } };
	struct fence f[2][2] = { 0 };

	app = (struct xkpi_app){ &p, 42, 0, out };
	now = lost = expired = calls = scans_done = 0;
	due = requested = -1;
	removed_at = remove;
	lose_at = loss;
	the_dev = NULL;
	for (int i = 0; i < 2; ++i) {
		f[i][0].finished = finished;
		jobs[i][0] = (struct drm_sched_job){ jobs[i]+1, &f[i][0], 2 };
		jobs[i][1] = (struct drm_sched_job){ NULL, &f[i][1], 1 };
		f[i][1].finished = remove < 0;
		r[i].funcs = op + i;
		r[i].sched.ready = 1;
		r[i].sched.pending_list = jobs[i] + (remove == 0);
	}
	xkpi_app_close(&dev, &app);
	assert(app.closing && f[0][0].finished == finished && f[1][0].finished == finished);
	if (remove < 0)
		assert(!calls && !expired && now == 1);
	else if (out)
		assert(calls == 2 && !expired && now == 1);
	else if (loss)
		assert(lost && !calls && !expired && now == loss);
	else if (remove > 3000)
		assert(!calls && expired == 1 && now == 3001 && scans_done <= 150);
	else
		assert(calls == 2 && !expired && now < 2000 && (!remove || scans_done > 1));
	the_dev = NULL;
}

int
main(void)
{
	trial(-1, 1, 0, 0);      /* both jobs already complete */
	trial(0, 1, 0, 1);       /* already out, no grace period */
	trial(0, 1, 0, 0);       /* visible at the first scan */
	trial(215, 1, 0, 0);     /* signaled heads waiting to be freed */
	trial(312, 0, 0, 0);     /* a live program is ahead on both rings */
	trial(3500, 0, 245, 0);  /* device lost while closing */
	puts("close: expecting one simulated three-second timeout");
	trial(3500, 0, 0, 0);    /* keep the original close deadline */
	puts("close: two rings, deferred heads, live peer, loss and deadline passed");
	return 0;
}
