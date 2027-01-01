/* SPDX-License-Identifier: MIT */
/* Only linked host callbacks use this synthetic GC segment. No device,
 * firmware, ring setup or queue submission. Each attempt starts at SDMA0. */
#include "sdma_v6_0.h"

enum idle_op { QUERY_PAIR, WAIT_PAIR };
struct idle_case {
	enum idle_op op;
	unsigned reads;
	u32 words[6];
	int result;
	bool usable;
};
static struct {
	const struct idle_case *test;
	unsigned reads;
	bool invalid;
} idle_sample;

static u32 sample_status(struct amdgpu_device *d, u32 reg, u32 flags)
{
	if (d != &gpu || d->rmmio || d->pdev || !d->no_hw_access || flags ||
	    !idle_sample.test || idle_sample.reads >= idle_sample.test->reads ||
	    idle_sample.reads >= ARRAY_SIZE(idle_sample.test->words) ||
	    reg != (idle_sample.reads & 1 ? 0x1885 : 0x1285)) {
		++unexpected;
		return 0;
	}
	u32 value = idle_sample.test->words[idle_sample.reads++];
	/* Let the linked callback see the exact input. An all-ones read
	 * satisfies the idle-bit test. Never accept it as evidence. */
	if (!value || value == ~0u) idle_sample.invalid = true;
	return value;
}

int discovery_sdma_idle(void)
{
	static const struct idle_case cases[] = {
		{ QUERY_PAIR, 1, {0}, false, false },
		{ QUERY_PAIR, 1, {2}, false, false },
		{ QUERY_PAIR, 2, {3, 2}, false, false },
		{ QUERY_PAIR, 2, {1, 1}, true, true },
		{ QUERY_PAIR, 2, {3, 5}, true, true },
		{ QUERY_PAIR, 2, {~0u, 1}, true, false },
		{ QUERY_PAIR, 2, {1, ~0u}, true, false },
		{ QUERY_PAIR, 2, {~0u, ~0u}, true, false },
		{ WAIT_PAIR, 2, {1, 1}, 0, true },
		{ WAIT_PAIR, 4, {2, 1, 3, 5}, 0, true },
		{ WAIT_PAIR, 6, {2, 1, 1, 2, 2, 1}, -ETIMEDOUT, false },
		{ WAIT_PAIR, 6, {1, 2, 2, 1, 1, 2}, -ETIMEDOUT, false },
		{ WAIT_PAIR, 6, {2, 1, 1, 2, 3, 5}, 0, true },
		{ WAIT_PAIR, 4, {0, 1, 3, 5}, 0, false },
		{ WAIT_PAIR, 4, {1, 0, 3, 5}, 0, false },
		{ WAIT_PAIR, 4, {~0u, 2, 3, 5}, 0, false },
		{ WAIT_PAIR, 2, {~0u, 1}, 0, false },
		{ WAIT_PAIR, 2, {1, ~0u}, 0, false },
		{ WAIT_PAIR, 2, {~0u, ~0u}, 0, false },
	};
	static u32 gc[8] = {0x1260};
	struct amdgpu_ip_block block = { .adev = &gpu, .version = &sdma_v6_0_ip_block };
	const struct amd_ip_funcs *ops = block.version->funcs;
	CHECK(ops && ops->wait_for_idle && ops->is_idle);
	CHECK(!sim.active && !gpu.pdev && !gpu.rmmio && !gpu.num_rings && !discovery_requests);
	gpu.no_hw_access = true;
	gpu.sdma.num_instances = 2;
	gpu.reg_offset[GC_HWIP][0] = gc;
	gpu.usec_timeout = 3;
	for (unsigned i = 0; i < ARRAY_SIZE(cases); ++i) {
		const struct idle_case *t = &cases[i];
		idle_sample.test = t;
		idle_sample.reads = 0;
		idle_sample.invalid = false;
		int result = t->op == WAIT_PAIR ? ops->wait_for_idle(&block) : ops->is_idle(&gpu);
		idle_sample.test = NULL;
		if (unexpected || idle_sample.reads != t->reads || result != t->result) {
			printf("SDMA idle case %u: reads %u/%u result %d/%d unexpected %u\n",
			    i, idle_sample.reads, t->reads, result, t->result, unexpected);
			return 1;
		}
		bool success = t->op == WAIT_PAIR ? !result : !!result;
		CHECK((success && !idle_sample.invalid) == t->usable);
	}
	CHECK(!gpu.num_rings && !discovery_requests && gpu.no_hw_access);
	printf("SDMA 6 idle: %u RAM scripts, fixture rejects split idle pairs and all-ones successes\n",
	    (unsigned)ARRAY_SIZE(cases));
	return 0;
}
