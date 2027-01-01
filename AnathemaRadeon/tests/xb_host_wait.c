/* SPDX-License-Identifier: MIT */
#ifdef NDEBUG
#error "The host wait test requires active assertions"
#endif
#include <assert.h>
#include <unistd.h>

#define XB_STDINT
#include "../xb/xb.h"

int
main(void)
{
	int chan = 0, cpu, ncpus;
	uint64_t deadline;
	void *outer, *inner;
	unsigned long first, second, state;

	alarm(10);

	xb_wait_prepare(&chan, xb_uptime_ns() - 1);
	assert(xb_wait_block() == XB_TIMEDOUT);
	assert(xb_wakeup(&chan, 0) == 0);

	deadline = xb_uptime_ns() + 5000000;
	xb_wait_prepare(&chan, deadline);
	assert(xb_wait_block() == XB_TIMEDOUT);
	assert(xb_uptime_ns() >= deadline);
	assert(xb_wakeup(&chan, 0) == 0);

	xb_wait_prepare(&chan, 0);
	xb_wait_cancel();
	assert(xb_wakeup(&chan, 0) == 0);

	xb_wait_prepare(&chan, 0);
	assert(xb_wakeup(&chan, 1) == 1);
	assert(xb_wait_block() == XB_WOKEN);
	assert(xb_wakeup(&chan, 0) == 0);

	outer = xb_spin_new();
	inner = xb_spin_new();
	assert(outer && inner && outer != inner);
	first = xb_spin_lock(outer);
	second = xb_spin_lock(inner);
	assert(first == 1 && second == 0);
	xb_spin_unlock(inner, second);
	state = xb_intr_disable();
	assert(state == 0);
	xb_intr_restore(state);
	xb_spin_unlock(outer, first);
	state = xb_intr_disable();
	assert(state == 1);
	xb_intr_restore(state);
	xb_spin_free(inner);
	xb_spin_free(outer);

	cpu = xb_cpu();
	ncpus = xb_ncpus();
	assert(cpu >= 0 && cpu < 64);
	assert(ncpus >= 1 && ncpus <= 64);
	assert(xb_mem_bytes() >= 1024 * 1024);
	alarm(0);
	return 0;
}
