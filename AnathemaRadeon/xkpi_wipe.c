/* SPDX-License-Identifier: MIT */
/* The shader units change hands clean (GC 9). Vector registers, scalar registers and the shared memory of the compute units keep what a shader
 * left in them, and a shader may read them before it writes. So on the queues that run shaders (graphics, compute), which share the units:
 *
 * - the units belong to one address space at a time. A job of another one waits until nothing runs or stands on the other queues; on its own
 *   queue the pipeline sync does that. While it waits, no other job gets past it, so nobody can keep it out by sending more.
 * - before its commands, outside of them and in the kernel's address space, the driver's shaders overwrite all three in every unit, and the
 *   queue waits for their end. The number of the wipe goes to memory then; the other queues' jobs of the same program wait for that number.
 * - after a reset of a queue or of the block, and when a program has ended (its number is given to the next one), the units count as unknown:
 *   the next job wipes, whoever sends it.
 *
 * No unit is left out: each dispatch is allowed on one unit only (COMPUTE_STATIC_THREAD_MGMT), for every active one by amdgpu's own list
 * (cu_info, from the chip's registers). In a unit, four waves with 256 vector registers each fill the four SIMDs, and as they are one group
 * with 64 KiB of shared memory they are all there at once; then 40 waves with 80 scalar registers each, all that a unit has (the sizes
 * are those of gfx_v9_0_do_edc_gpr_workarounds). A program's commands can't change that: every register a dispatch reads is set anew. */
#include "amdgpu.h"
#include "amdgpu_ids.h"
#include "amdgpu_job.h"
#include "amdgpu_ring.h"
#include "amdgpu_vm.h"
#include "soc15d.h"
#include <drm/gpu_scheduler.h>
#include "xb/xb.h"
#include "xkpi_apps.h"
#include "xkpi_chip.h"

enum { NOBODY = 0, UNKNOWN = ~0u };	/* beside the pasids */
enum { SEQ = 0, CODE = 4096, IBS = 8192, IB_BYTES = 12288, SIZE = IBS + 2 * IB_BYTES };	/* the buffer's parts, bytes */
enum { COMPUTE = 1 << 1 };		/* a packet header's bit: this is for a compute shader. The graphics queue wants it */
enum { MORE = 40 };			/* dwords on a ring: sync, command buffer, wait, number */

static DEFINE_SPINLOCK(lock);
static struct amdgpu_bo *bo;
static u64 bo_gpu;
static u32 *bo_cpu;
static u32 ib_len[2];
static u32 owner = UNKNOWN;		/* who may send jobs */
static u32 on_chip = UNKNOWN;		/* whose job went to a queue last */
static u32 number;			/* of the last wipe that went to a queue */
static struct dma_fence *turn;		/* the job the units go over to: its "scheduled" */
static struct dma_fence *before;	/* what stood in front of the last wipe on its queue */
static struct dma_fence *passed[AMDGPU_MAX_RINGS];	/* "scheduled" of each queue's last job that was let through: it may be on its way */
static u32 seen[AMDGPU_MAX_RINGS];	/* the wipe a queue has waited for */
static unsigned long halted;		/* queues that a reset of the block has emptied, and that take no jobs yet */
static struct amdgpu_job *now[AMDGPU_MAX_RINGS];
unsigned int xkpi_wipes;		/* how many so far */

static int
shares_units(struct amdgpu_ring *ring)
{
	return (ring != NULL && !ring->no_scheduler && (ring->funcs->type == AMDGPU_RING_TYPE_GFX || ring->funcs->type == AMDGPU_RING_TYPE_COMPUTE));
}

static int open_yet(struct dma_fence *f) { return (f != NULL && !dma_fence_is_signaled(f)); }

static void
keep(struct dma_fence **slot, struct dma_fence *f)
{
	struct dma_fence *old = *slot;

	*slot = dma_fence_get(f);
	dma_fence_put(old);
}

/* the newest job on the ring, or NULL when it has ended (as amdgpu_fence_wait_empty) */
static struct dma_fence *
newest(struct amdgpu_ring *ring)
{
	struct dma_fence *f;

	if (amdgpu_fence_count_emitted(ring) == 0)
		return (NULL);
	rcu_read_lock();
	f = rcu_dereference(ring->fence_drv.fences[READ_ONCE(ring->fence_drv.sync_seq) & ring->fence_drv.num_fences_mask]);
	if (f != NULL && !dma_fence_get_rcu(f))
		f = NULL;
	rcu_read_unlock();
	if (f != NULL && dma_fence_is_signaled(f)) {
		dma_fence_put(f);
		f = NULL;
	}
	return (f);
}

/* what a job still has to wait for on the other queues, or NULL */
static struct dma_fence *
others_work(struct amdgpu_ring *ring)
{
	struct amdgpu_device *adev = ring->adev;
	struct dma_fence *f;
	int i;

	for (i = 0; i < adev->num_rings; i++) {
		if (adev->rings[i] == ring || !shares_units(adev->rings[i]))
			continue;
		if (open_yet(passed[i]))
			return (dma_fence_get(passed[i]));
		if ((f = newest(adev->rings[i])) != NULL)
			return (f);
	}
	return (NULL);
}

/* the scheduler asks again and again until there is nothing to wait for; then the job goes to the ring at once */
struct dma_fence *
xkpi_wipe_prepare(struct drm_sched_job *sj, struct drm_sched_entity *entity)
{
	struct dma_fence *dep = amdgpu_sched_ops.prepare_job(sj, entity), *mine = &sj->s_fence->scheduled;
	struct amdgpu_ring *ring = to_amdgpu_ring(entity->rq->sched);
	struct amdgpu_job *job = to_amdgpu_job(sj);
	unsigned long f;

	if (dep != NULL || bo == NULL || job->vmid == 0 || sj->s_fence->finished.error != 0 || !shares_units(ring))
		return (dep);
	spin_lock_irqsave(&lock, f);
	if (turn != mine && open_yet(turn))
		dep = dma_fence_get(turn);
	else if (turn == mine || owner != job->pasid || on_chip != job->pasid) {
		if (turn != mine)
			keep(&turn, mine);
		owner = job->pasid;
		dep = others_work(ring);
	} else if (seen[ring->idx] != number && open_yet(before))
		dep = dma_fence_get(before);	/* its time on the ring must not begin while another program's job holds up the wipe */
	if (dep == NULL)
		keep(&passed[ring->idx], mine);
	spin_unlock_irqrestore(&lock, f);
	return (dep);
}

/* the packets, for the job that amdgpu_ib_schedule puts on the ring: the first thing it writes, in front of all it could leave out */
static void
wipe(struct amdgpu_ring *ring)
{
	const int comp = ring->funcs->type == AMDGPU_RING_TYPE_COMPUTE;
	struct amdgpu_ib ib = { .gpu_addr = bo_gpu + IBS + comp * IB_BYTES, .length_dw = ib_len[comp] };
	u64 at = bo_gpu + SEQ;

	ring->funcs->emit_pipeline_sync(ring);
	ring->funcs->emit_ib(ring, NULL, &ib, 0);
	amdgpu_ring_write(ring, PACKET3(PACKET3_WRITE_DATA, 3));
	amdgpu_ring_write(ring, WRITE_DATA_DST_SEL(5) | WR_CONFIRM);
	amdgpu_ring_write(ring, lower_32_bits(at));
	amdgpu_ring_write(ring, upper_32_bits(at));
	amdgpu_ring_write(ring, ++number);
	seen[ring->idx] = number;
	xkpi_wipes++;
}

static void
start(struct amdgpu_ring *ring)
{
	struct amdgpu_job *job = now[ring->idx];
	struct dma_fence *f;
	unsigned long flags;
	u64 at = bo_gpu + SEQ;

	if (job == NULL || job->vmid == 0 || bo == NULL)
		return;
	f = newest(ring);
	spin_lock_irqsave(&lock, flags);
	if (on_chip != job->pasid) {
		wipe(ring);
		on_chip = job->pasid;
		keep(&before, f);
	} else if (seen[ring->idx] != number) {
		amdgpu_ring_write(ring, PACKET3(PACKET3_WAIT_REG_MEM, 5));
		amdgpu_ring_write(ring, WAIT_REG_MEM_MEM_SPACE(1) | WAIT_REG_MEM_FUNCTION(5));	/* until it is as high */
		amdgpu_ring_write(ring, lower_32_bits(at));
		amdgpu_ring_write(ring, upper_32_bits(at));
		amdgpu_ring_write(ring, number);
		amdgpu_ring_write(ring, 0xffffffff);
		amdgpu_ring_write(ring, 4);
		seen[ring->idx] = number;
	}
	spin_unlock_irqrestore(&lock, flags);
	dma_fence_put(f);
}

struct dma_fence *
xkpi_wipe_run(struct drm_sched_job *sj)
{
	struct amdgpu_ring *ring = to_amdgpu_ring(sj->sched);
	struct amdgpu_job *job = to_amdgpu_job(sj);
	struct dma_fence *f;
	unsigned long flags;
	int i, refuse = 0;

	if (!shares_units(ring) || bo == NULL || job->vmid == 0)
		return (amdgpu_sched_ops.run_job(sj));
	/* the rule once more, where it counts: jobs that run again after a reset come here without having been asked */
	if (READ_ONCE(on_chip) != job->pasid)
		for (i = 0; i < ring->adev->num_rings; i++)
			refuse |= !test_bit(i, &halted) && ring->adev->rings[i] != ring && shares_units(ring->adev->rings[i]) && amdgpu_fence_count_emitted(ring->adev->rings[i]) != 0;
	if (refuse && sj->s_fence->finished.error == 0) {
		printf("AnathemaRadeon: %s: a job is dropped: another program's work is on the shader units\n", ring->name);
		dma_fence_set_error(&sj->s_fence->finished, -ECANCELED);
	}
	now[ring->idx] = job;
	f = amdgpu_sched_ops.run_job(sj);
	now[ring->idx] = NULL;
	if (IS_ERR(f)) {		/* what was written may have been taken back */
		spin_lock_irqsave(&lock, flags);
		on_chip = UNKNOWN;
		seen[ring->idx] = 0;
		spin_unlock_irqrestore(&lock, flags);
	}
	return (f);
}

/* The ring was reset and is empty: nobody knows how far a wipe came. NULL: the whole block was, and xkpi_wipe_back() says which ring is in use again */
void
xkpi_wipe_unknown(struct amdgpu_ring *ring)
{
	unsigned long f;

	spin_lock_irqsave(&lock, f);
	on_chip = UNKNOWN;
	if (ring != NULL)
		seen[ring->idx] = 0;
	else {
		memset(seen, 0, sizeof(seen));
		halted = ~0ul;
	}
	spin_unlock_irqrestore(&lock, f);
}

void xkpi_wipe_back(struct amdgpu_ring *ring) { clear_bit(ring->idx, &halted); }

/* after what runs again is on the ring: a wipe that got lost and that the owner's jobs on other queues stand waiting for is made up for */
void
xkpi_wipe_made_up(struct amdgpu_ring *ring)
{
	unsigned long f;

	if (bo == NULL || !shares_units(ring) || !ring->sched.ready || READ_ONCE(on_chip) != UNKNOWN || READ_ONCE(bo_cpu[SEQ]) == READ_ONCE(number))
		return;
	if (amdgpu_ring_alloc(ring, MORE) != 0)
		return;
	spin_lock_irqsave(&lock, f);
	wipe(ring);
	spin_unlock_irqrestore(&lock, f);
	amdgpu_ring_commit(ring);
}

/* a program has gone; amdgpu gives its number to the next one */
void
xkpi_wipe_gone(u32 pasid)
{
	unsigned long f;

	spin_lock_irqsave(&lock, f);
	if (on_chip == pasid)
		on_chip = UNKNOWN;
	if (owner == pasid)
		owner = UNKNOWN;
	spin_unlock_irqrestore(&lock, f);
}

/* ---- the shaders and the two command buffers ---- */

static u32
code_vector(u32 *c)
{
	u32 n = 0, i;

	c[n++] = 0xbf8a0000;						/* s_barrier: all four are here */
	c[n++] = 0x24040082, c[n++] = 0x7e020280;			/* v_lshlrev_b32 v2, 2, v0; v_mov_b32 v1, 0 */
	for (i = 0; i < 64; i++)
		c[n++] = 0xd81a0000 | i << 10, c[n++] = 0x00000102;	/* ds_write_b32 v2, v1 offset:i * 1024 */
	for (i = 0; i < 256; i++)
		c[n++] = 0x7e000280 | i << 17;				/* v_mov_b32 v<i>, 0 */
	c[n++] = 0xbf810000;
	return (n);
}

static u32
code_scalar(u32 *c)
{
	u32 n = 0, i;

	c[n++] = 0xbf8a0000, c[n++] = 0xbf8e007f;			/* s_barrier; s_sleep 127: the unit's other group comes meanwhile */
	for (i = 0; i < 108; i++)
		c[n++] = 0xbe800080 | i << 16;				/* s_mov_b32 s<i>, 0; the last six are flat_scratch, xnack_mask, vcc */
	c[n++] = 0xbf810000;
	return (n);
}

static u32
set(u32 *ib, u32 n, int comp, u32 reg, const u32 *v, int count)
{
	int i;

	ib[n++] = PACKET3(PACKET3_SET_SH_REG, count) | (comp ? 0 : COMPUTE);
	ib[n++] = reg;
	for (i = 0; i < count; i++)
		ib[n++] = v[i];
	return (n);
}

static u32
commands(struct amdgpu_device *adev, u32 *ib, int comp)
{
	static const struct { u32 threads, rsrc[2], groups; } kind[2] = {
		{ 4 * 64, { 0x002c033f, 0x84 | 128 << 15 }, 1 },	/* 4 waves: 256 vector registers, 64 KiB shared */
		{ 20 * 64, { 0x002c0240, 0x84 }, 2 },			/* 20 waves: 80 scalar registers */
	};
	const u32 zero[4] = { 0 };
	u32 n = 0, unit;
	int k, se, sh, i;

	n = set(ib, n, comp, 0x204, zero, 3);				/* COMPUTE_START_X, Y, Z */
	n = set(ib, n, comp, 0x218, zero, 1);				/* TMPRING_SIZE: no scratch */
	for (k = 0; k < 2; k++) {
		const u64 at = (bo_gpu + CODE + k * 2048) >> 8;

		n = set(ib, n, comp, 0x207, (u32[]){ kind[k].threads, 1, 1 }, 3);		/* NUM_THREAD */
		n = set(ib, n, comp, 0x20c, (u32[]){ lower_32_bits(at), upper_32_bits(at) }, 2);	/* PGM */
		n = set(ib, n, comp, 0x212, kind[k].rsrc, 2);
		for (se = 0; se < adev->gfx.config.max_shader_engines; se++)
			for (sh = 0; sh < adev->gfx.config.max_sh_per_se; sh++)
				for (i = 0; i < 16; i++) {
					if (!(adev->gfx.cu_info.bitmap[0][se][sh] >> i & 1))
						continue;
					unit = 1u << (i + 16 * sh);
					n = set(ib, n, comp, 0x215, (u32[]){ 0, se == 0 ? unit : 0, se == 1 ? unit : 0 }, 3);	/* LIMITS, SE0, SE1 */
					n = set(ib, n, comp, 0x219, (u32[]){ se == 2 ? unit : 0, se == 3 ? unit : 0 }, 2);
					ib[n++] = PACKET3(PACKET3_DISPATCH_DIRECT, 3) | (comp ? 0 : COMPUTE);
					ib[n++] = kind[k].groups, ib[n++] = 1, ib[n++] = 1, ib[n++] = 1;
				}
		/* CS_PARTIAL_FLUSH. After the first kind as well: a wave still there would keep the 40 of the second from standing side by side */
		ib[n++] = PACKET3(PACKET3_EVENT_WRITE, 0), ib[n++] = EVENT_TYPE(7) | EVENT_INDEX(4);
	}
	while (n & 7)
		ib[n++] = PACKET3(PACKET3_NOP, 0x3fff);
	return (n);
}

/* before the first program. 0, or why not */
int
xkpi_wipe_init(struct amdgpu_device *adev)
{
	static struct amdgpu_ring_funcs funcs[2];
	int i, r;

	if (xkpi_chip->gc != XKPI_GC9 || bo != NULL)
		return (0);
	/* a unit takes about 22 dwords for each kind */
	if (adev->gfx.config.max_shader_engines > 4 || adev->gfx.config.max_sh_per_se > 2 || adev->gfx.cu_info.number == 0 ||
	    adev->gfx.cu_info.number * 44 + 60 > IB_BYTES / 4)
		return (-EINVAL);
	for (i = 0; i < adev->num_rings; i++) {		/* one table for the graphics queue, one for the compute queues */
		struct amdgpu_ring *ring = adev->rings[i];
		int comp;

		if (!shares_units(ring))
			continue;
		comp = ring->funcs->type == AMDGPU_RING_TYPE_COMPUTE;
		if (ring->funcs->insert_start != NULL)
			return (-EEXIST);
		if (funcs[comp].emit_ib == NULL) {
			funcs[comp] = *ring->funcs;
			funcs[comp].insert_start = start;
			funcs[comp].emit_frame_size += MORE;
		}
	}
	r = amdgpu_bo_create_kernel(adev, SIZE, PAGE_SIZE, AMDGPU_GEM_DOMAIN_GTT, &bo, &bo_gpu, (void **)&bo_cpu);
	if (r != 0)
		return (r);
	memset(bo_cpu, 0, SIZE);
	code_vector(bo_cpu + CODE / 4);
	code_scalar(bo_cpu + (CODE + 2048) / 4);
	for (i = 0; i < 2; i++)
		ib_len[i] = commands(adev, bo_cpu + (IBS + i * IB_BYTES) / 4, i);
	wmb();
	for (i = 0; i < adev->num_rings; i++)
		if (shares_units(adev->rings[i]))
			adev->rings[i]->funcs = &funcs[adev->rings[i]->funcs->type == AMDGPU_RING_TYPE_COMPUTE];
	printf("AnathemaRadeon: the %u shader units are wiped between programs\n", adev->gfx.cu_info.number);
	return (0);
}
