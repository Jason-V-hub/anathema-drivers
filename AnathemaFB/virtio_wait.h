// Waiting for the host, with a limit. The clock alone must not decide: when the VM was paused (or the thread got no processor) for
// longer than the limit, the time is over at the first look, and the host has had no time at all.
// SPDX-License-Identifier: MIT
#pragma once

// After the limit it is looked at for VG_LATE_MS more (QEMU's 3D side reports what is done every 10 ms). Between two looks at most
// VG_LATE_STEP_MS count, so another pause in there doesn't use it up. A host that is really silent costs that much more, once a wait.
enum { VG_LATE_MS = 64, VG_LATE_STEP_MS = 4 };
struct VgLate {
	uint64_t last = 0, waited = 0;
	bool over(uint64_t end)                 // asked after a look that found nothing. True: give up
	{
		const uint64_t now = mach_absolute_time();
		if (now < end) return false;
		uint64_t most, step;
		nanoseconds_to_absolutetime(VG_LATE_MS * 1000000ull, &most);
		nanoseconds_to_absolutetime(VG_LATE_STEP_MS * 1000000ull, &step);
		if (last) waited += now - last < step ? now - last : step;
		last = now;
		return waited >= most;
	}
};

// sleeps on the device's completion event until done() holds, the deadline passes, the client closes or the thread
// is aborted. Under g->lock. Polls the queue as well (a lost interrupt costs 2 ms, not a hang).
// A limit under a second is a program's own beat and ends on time (0: one look); from a second on it is there against a hang.
template <typename F> static IOReturn waitUntil(VGPU *g, uint64_t timeoutNs, volatile bool *closing, F done)
{
	uint64_t end = ~0ull;
	if (timeoutNs != ~0ull) {
		uint64_t abs;
		nanoseconds_to_absolutetime(timeoutNs, &abs);
		end = mach_absolute_time() + abs;
		if (end < abs) end = ~0ull;
	}
	const bool beat = timeoutNs < 1000000000ull;
	VgLate late;
	for (;;) {
		vgReap(g);
		if (done()) return kIOReturnSuccess;
		if (*closing) return kIOReturnAborted;
		if (beat ? mach_absolute_time() >= end : late.over(end)) return kIOReturnTimeout;
		uint64_t step;
		clock_interval_to_deadline(g->irqMode == VGPU_IRQ_POLL ? 200 : 2000, kMicrosecondScale, &step);
		if (beat && step > end) step = end;
		if (IOLockSleepDeadline(g->lock, &g->event, step, THREAD_ABORTSAFE) == THREAD_INTERRUPTED)
			return kIOReturnAborted;
	}
}
