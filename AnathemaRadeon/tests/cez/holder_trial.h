/* SPDX-License-Identifier: MIT */

/* No other jobs run in this host process. Fill both ordinary places
 * before asking the scheduler for the third job's actual dependency.
 * With pauses off, before_vmid never consults the ring. */
static struct dma_fence *
holder_before(struct dma_fence **input)
{
	struct amdgpu_job job = {0};
	struct drm_sched_fence *sf;
	struct dma_fence *dep = NULL;
	unsigned long flags;
	int third = xkpi_wipe_third, pauses = xkpi_wipe_pauses;

	job.vm = kzalloc(sizeof(*job.vm), GFP_KERNEL);
	if (job.vm == NULL)
		return (NULL);
	sf = kzalloc(sizeof(*sf), GFP_KERNEL);
	if (sf == NULL) {
		kfree(job.vm);
		return (NULL);
	}
	/* line_ops frees the allocation at the address of the fence. */
	_Static_assert(offsetof(struct drm_sched_fence, scheduled) == 0, "first member");
	dma_fence_init(&sf->scheduled, &line_ops, &pause_lock, dma_fence_context_alloc(1), 1);
	job.vm->pasid = job.pasid = 123;
	job.base.s_fence = sf;
	spin_lock_irqsave(&lock, flags);
	if (holds[0] != NULL || holds[1] != NULL || open_yet(turn)) {
		spin_unlock_irqrestore(&lock, flags);
		goto out;
	}
	keep(&holds[0], input[0]);
	keep(&holds[1], input[1]);
	spin_unlock_irqrestore(&lock, flags);

	xkpi_wipe_pauses = xkpi_wipe_third = 0;
	dep = before_vmid(&job.base, NULL);
	xkpi_wipe_third = third;
	xkpi_wipe_pauses = pauses;
	spin_lock_irqsave(&lock, flags);
	keep(&holds[0], NULL);
	keep(&holds[1], NULL);
	spin_unlock_irqrestore(&lock, flags);
out:
	dma_fence_signal(&sf->scheduled);
	dma_fence_put(&sf->scheduled);
	kfree(job.vm);
	return (dep);
}

enum holder_path { DIRECT, VIA_VMID, NO_PAIR, NO_ARRAY };

static int
holder_trial(int winner, int ready, enum holder_path path)
{
	struct dma_fence *input[2], *dep = NULL;
	int i, r = -ENOMEM;

	for (i = 0; i < 2; i++) {
		input[i] = kzalloc(sizeof(*input[i]), GFP_ATOMIC);
		if (input[i] == NULL)
			goto out;
		dma_fence_init(input[i], &line_ops, &pause_lock, dma_fence_context_alloc(1), 1);
	}
	if (ready == 1)
		dma_fence_signal(input[winner]);
	/* either_holder takes both references, even on its one-place fallback. */
	r = -EIO;
	if (path == VIA_VMID)
		dep = holder_before(input);
	else {
		holder_fail_at = path == NO_PAIR ? 1 : path == NO_ARRAY ? 2 : 0;
		dep = either_holder(dma_fence_get(input[0]), dma_fence_get(input[1]));
		if (path != DIRECT) {
			/* The caller still owns one reference to each input.
			 * Exactly one extra reference survives, on the fallback. */
			if (!holder_fail_at && dep == input[0] &&
			    kref_read(&input[0]->refcount) == 2 && kref_read(&input[1]->refcount) == 1)
				r = 0;
			holder_fail_at = 0;
			goto out;
		}
	}
	if (dep == NULL || dep == input[0] || dep == input[1])
		goto out;
	/* Exercise the callback route used by a waiting entity, too. */
	if (ready == 2)
		dma_fence_enable_sw_signaling(dep);
	if (ready != 1) {
		if (dma_fence_is_signaled(dep))
			goto out;
		dma_fence_signal(input[winner]);
	}
	if (dma_fence_wait_timeout(dep, false, HZ) > 0 && dma_fence_is_signaled(input[winner]) &&
	    !dma_fence_is_signaled(input[1 - winner]))
		r = 0;
out:
	while (i > 0) {
		struct dma_fence *f = input[--i];

		if (!dma_fence_is_signaled(f))
			dma_fence_signal(f);
		dma_fence_put(f);
	}
	dma_fence_put(dep);
	return (r);
}

int xkpi_test_holders(void);
int
xkpi_test_holders(void)
{
	int r;

	if ((r = holder_trial(0, 0, NO_PAIR)) != 0 || (r = holder_trial(0, 0, NO_ARRAY)) != 0)
		return (r);
	if ((r = holder_trial(1, 2, VIA_VMID)) != 0 || (r = holder_trial(0, 2, VIA_VMID)) != 0)
		return (r);
	if ((r = holder_trial(1, 0, DIRECT)) != 0 || (r = holder_trial(0, 0, DIRECT)) != 0)
		return (r);
	if ((r = holder_trial(1, 1, DIRECT)) != 0 || (r = holder_trial(1, 2, DIRECT)) != 0)
		return (r);
	return (holder_trial(0, 2, DIRECT));
}
