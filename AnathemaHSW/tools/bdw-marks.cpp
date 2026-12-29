// bdw-marks: does the clearing between two programs work? Only with the test build AnathemaBDW-MARKS-TEST-NEVER-SHIP (AnathemaBDW/build.sh); every other build refuses the second program.
// As root, booted with anbdw3d=1 anbdw3dclient=1 anbdwmarks=1. Four programs, one after another: one leaves marks in registers and local memory (tests/marksjob.h), the next looks for them,
// first with the clearing taken out, then with it. Exit 0 ("bdw-marks stay" ends 5 s later): found everywhere without it, nowhere with it, and every thread was looked at. SPDX-License-Identifier: MIT
#define main askMain
#include "bdw-ask.cpp"
#undef main
#define HGT_GEN 8
#include "../hgt_eu.cpp"
#include "../tests/marksjob.h"
extern "C" pid_t waitpid(pid_t, int *, int);
enum : uint32_t { VA = 0x400000, PAGES = EU_PAGES + 1, PATTERN = 0xb1a5f00d };
static bool one(char mode, bool look, MarksSeen *seen)
{
	Conn k = {}; const uint64_t zero = 0; uint64_t a = 0, l = 0;
	io_object_t s = IOServiceGetMatchingService(0, IOServiceMatching("AnathemaBDWGPU"));
	if (!s) { snprintf(why, sizeof why, "no driver"); return false; }
	MUST((uint32_t)IOServiceOpen(s, mach_task_self(), (uint32_t)mode << 24 ^ AGPU_CLIENT_TYPE, &k.c));
	agpu_vm_init vi = {1ull << 30, 1 << 20}; MUST(call(k, AGPU_VM_INIT, &vi, sizeof vi));
	agpu_channel_alloc ca; memset(&ca, 0, sizeof ca); ca.tt_ctxdma_handle = AGPU_ENGINE_RUNLIST_GR; MUST(call(k, AGPU_CHANNEL_ALLOC, &ca, sizeof ca, &ca, sizeof ca));
	MUST(call(k, AGPU_SYNC_CREATE, nullptr, 0, nullptr, 0, &zero, 1, &k.sync, 1));
	agpu_bo_new n; memset(&n, 0, sizeof n); n.info.domain = AGPU_BO_DOMAIN_GART | AGPU_BO_DOMAIN_MAPPABLE; n.info.size = PAGES * 4096;
	MUST(call(k, AGPU_BO_NEW, &n, sizeof n, &n, sizeof n));
	MUST((uint32_t)IOConnectMapMemory64(k.c, (uint32_t)n.info.map_handle, mach_task_self(), &a, &l, 1));
	agpu_vm_bind_op o = {AGPU_VM_BIND_OP_MAP, 0, n.info.handle, 0, VA, 0, PAGES * 4096};
	agpu_vm_bind b; memset(&b, 0, sizeof b); b.op_count = 1; b.op_ptr = (uint64_t)&o; MUST(call(k, AGPU_VM_BIND, &b, sizeof b));
	uint32_t *m = (uint32_t *)a;
	const uint32_t bytes = marksJob(m + EU_PAGES * 1024, m, VA, PATTERN, look);
	agpu_exec_push push = {VA + EU_PAGES * 4096, bytes, 0}; agpu_sync sig = {AGPU_SYNC_TIMELINE, (uint32_t)k.sync, 1};
	agpu_exec e; memset(&e, 0, sizeof e); e.channel = (uint32_t)ca.channel; e.push_count = 1; e.push_ptr = (uint64_t)&push; e.sig_count = 1; e.sig_ptr = (uint64_t)&sig;
	MUST(call(k, AGPU_EXEC, &e, sizeof e));
	uint64_t first = 0; struct { agpu_sync_wait w; agpu_sync_point p; } w = {{20000000000ull, AGPU_SYNC_WAIT_ALL, 1}, {(uint32_t)k.sync, 0, 1}};
	MUST(call(k, AGPU_SYNC_WAIT, &w, sizeof w, nullptr, 0, nullptr, 0, &first, 1));
	*seen = marksSeen(m);
	return true;
}
int main(int argc, char **)
{
	if (geteuid()) { printf("as root\n"); return 2; }
	bool good = true;
	for (int i = 0; i < 4; i++) {
		const bool kept = i < 2, look = i & 1;
		fflush(stdout);
		const pid_t c = fork();
		if (!c) {
			MarksSeen m = {};
			if (!one(kept ? 'K' : 'C', look, &m)) { printf("no: %s, %s: %s; ", kept ? "without clearing" : "with clearing", look ? "look" : "leave", why); fflush(stdout); _exit(1); }
			if (!look) _exit(0);
			const bool ok = m.threads == 336 && m.slms == 6 && (kept ? m.hit == 336 && m.regs >= 336 * 110 && m.words == 6 * 16384 : !m.hit && !m.regs && !m.words);
			printf("%s%s: looked at %u threads, %u local memories, found %u registers, %u dwords; ", ok ? "" : "WRONG ", kept ? "clearing taken out" : "with the clearing", m.threads, m.slms, m.regs, m.words);
			fflush(stdout); _exit(!ok);
		}
		int st = 1; if (c < 0 || waitpid(c, &st, 0) != c || st) good = false;
	}
	printf("%s\n", good ? "yes" : "no");
	if (argc > 1) { fflush(stdout); usleep(5000000); }          // bdw-marks stay: the test harness looks once a second which file a running program is; all four programs together live shorter than that
	return !good;
}
