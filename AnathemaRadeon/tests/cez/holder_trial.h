/* SPDX-License-Identifier: MIT */

static int
holder_trial(int winner, int ready)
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
	dep = either_holder(dma_fence_get(input[0]), dma_fence_get(input[1]));
	if (dep == NULL || dep == input[0])
		goto out;
	r = -EIO;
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

	if ((r = holder_trial(1, 0)) != 0 || (r = holder_trial(0, 0)) != 0)
		return (r);
	if ((r = holder_trial(1, 1)) != 0 || (r = holder_trial(1, 2)) != 0)
		return (r);
	return (holder_trial(0, 2));
}
