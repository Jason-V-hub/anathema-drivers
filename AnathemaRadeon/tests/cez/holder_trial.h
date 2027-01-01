/* SPDX-License-Identifier: MIT */

/* No other jobs run in this host process. Fill every eligible place
 * before asking the scheduler for another job's actual dependency.
 * With pauses off, before_vmid never consults the ring. */
static struct dma_fence *
holder_before(struct dma_fence **input, int n)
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
	if (holds[0] != NULL || holds[1] != NULL || holds[2] != NULL || open_yet(turn)) {
		spin_unlock_irqrestore(&lock, flags);
		goto out;
	}
	for (int i = 0; i < n; i++)
		keep(&holds[i], input[i]);
	/* A returning holder keeps just one place after a change of
	 * eligibility. A newcomer still cannot claim the extra one. */
	if (holder_place(&sf->scheduled, HOLDERS) != -1 ||
	    (n == 3 && holder_place(input[2], HOLDERS) != -2))
		goto clear;
	spin_unlock_irqrestore(&lock, flags);

	xkpi_wipe_pauses = 0;
	xkpi_wipe_third = n == 3;
	dep = before_vmid(&job.base, NULL);
	xkpi_wipe_third = third;
	xkpi_wipe_pauses = pauses;
	spin_lock_irqsave(&lock, flags);
clear:
	for (int i = 0; i < n; i++)
		keep(&holds[i], NULL);
	spin_unlock_irqrestore(&lock, flags);
out:
	dma_fence_signal(&sf->scheduled);
	dma_fence_put(&sf->scheduled);
	kfree(job.vm);
	return (dep);
}

enum holder_path { DIRECT, VIA_VMID, NO_PAIR, NO_ARRAY };

static int
holder_trial(int n, int winner, int ready, enum holder_path path)
{
	struct dma_fence *input[3] = {0}, *dep = NULL;
	int i, r = -ENOMEM;

	for (i = 0; i < n; i++) {
		input[i] = kzalloc(sizeof(*input[i]), GFP_ATOMIC);
		if (input[i] == NULL)
			goto out;
		dma_fence_init(input[i], &line_ops, &pause_lock, dma_fence_context_alloc(1), 1);
	}
	if (ready == 1)
		dma_fence_signal(input[winner]);
	r = -EIO;
	if (path == DIRECT)
		dep = any_holder(dma_fence_get(input[0]), dma_fence_get(input[1]), NULL);
	else {
		holder_fail_at = path == NO_PAIR ? 1 : path == NO_ARRAY ? 2 : 0;
		dep = holder_before(input, n);
		if (path != VIA_VMID) {
			/* Keep exactly one extra reference to the original
			 * fallback, even when it was the third place. */
			int k = n == 3 ? 2 : 0;
			int ok = !holder_fail_at && dep == input[k];

			for (int j = 0; j < n; j++)
				ok &= kref_read(&input[j]->refcount) == (j == k ? 2u : 1u);
			holder_fail_at = 0;
			r = ok ? 0 : -EIO;
			goto out;
		}
	}
	if (dep == NULL || dep == input[0] || dep == input[1] || dep == input[2])
		goto out;
	/* Exercise the callback route used by a waiting entity, too. */
	if (ready == 2)
		dma_fence_enable_sw_signaling(dep);
	if (ready != 1) {
		if (dma_fence_is_signaled(dep))
			goto out;
		dma_fence_signal(input[winner]);
	}
	if (dma_fence_wait_timeout(dep, false, HZ) <= 0)
		goto out;
	for (int j = 0; j < n; j++)
		if (!!dma_fence_is_signaled(input[j]) != (j == winner))
			goto out;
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

	for (int n = 2; n <= 3; n++) {
		if ((r = holder_trial(n, 0, 0, NO_PAIR)) != 0 || (r = holder_trial(n, 0, 0, NO_ARRAY)) != 0)
			return (r);
		for (int j = 0; j < n; j++)
			if ((r = holder_trial(n, j, 2, VIA_VMID)) != 0)
				return (r);
	}
	for (int ready = 0; ready <= 2; ready++)
		for (int j = 0; j < 2; j++)
			if ((r = holder_trial(2, j, ready, DIRECT)) != 0)
				return (r);
	return (0);
}
