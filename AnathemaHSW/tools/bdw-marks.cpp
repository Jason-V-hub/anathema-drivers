// bdw-marks: does the clearing between two programs work? Only with the test build AnathemaBDW-MARKS-TEST-NEVER-SHIP (AnathemaBDW/build.sh); every other build refuses the second program.
// As root, booted with anbdw3d=1 anbdw3dclient=1 anbdwmarks=1. Four programs, one after another: one leaves marks in registers and local memory (tests/marksjob.h), the next looks for them,
// first with the clearing taken out, then with it. Exit 0 ("bdw-marks stay" ends 5 s later; any other word is a file: what is about to be done goes there, on the drive before it is done): found everywhere without it, nowhere with it, and every thread was looked at. SPDX-License-Identifier: MIT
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
#ifndef O_APPEND
#define O_APPEND 8
#endif
enum { FULLFSYNC = 51 };                // F_FULLFSYNC, <fcntl.h>
static const char *gFile;
static void note(const char *what)
{
	const int f = gFile ? open(gFile, O_WRONLY | O_CREAT | O_APPEND, 0644) : -1;
	if (f < 0) return;
	if (write(f, what, strlen(what)) && write(f, "\n", 1)) fcntl(f, FULLFSYNC);
	close(f);
}
int main(int argc, char **argv)
{
	if (argc > 1 && strcmp(argv[1], "stay")) gFile = argv[1];
	if (geteuid()) { printf("as root\n"); return 2; }
	bool good = true;
	for (int i = 0; i < 4; i++) {
		const bool kept = i < 2, look = i & 1;
		fflush(stdout);
		char said[300]; snprintf(said, sizeof said, "bdw-marks %d of 4 begins: %s, %s", i + 1, kept ? "clearing taken out" : "with the clearing", look ? "look" : "leave marks"); note(said);
		const pid_t c = fork();
		if (!c) {
			MarksSeen m = {};
			if (!one(kept ? 'K' : 'C', look, &m)) { printf("no: %s, %s: %s; ", kept ? "without clearing" : "with clearing", look ? "look" : "leave", why); fflush(stdout); snprintf(said, sizeof said, "NO ANSWER: %s", why); note(said); _exit(2); }
			if (!look) _exit(0);
			const bool ok = m.threads == 336 && m.slms == 6 && (kept ? m.hit == 336 && m.regs >= 336 * 110 && m.words == 6 * 16384 : !m.hit && !m.regs && !m.words);
			snprintf(said, sizeof said, "%s%s: looked at %u threads, %u local memories, found %u registers in %u threads, %u dwords", ok ? "" : "WRONG ", kept ? "clearing taken out" : "with the clearing", m.threads, m.slms, m.regs, m.hit, m.words);
			printf("%s; ", said); note(said); fflush(stdout); _exit(!ok);
		}
		int st = 1; if (c < 0 || waitpid(c, &st, 0) != c || st) good = false;
		if (c < 0 || (st && st != 1 << 8)) { note("stopped: nothing more is sent to the chip"); break; }        // a job without an answer or a program that died; wrong numbers alone are no danger, and the other half still says something
	}
	printf("%s\n", good ? "yes" : "no");
	note(good ? "bdw-marks: yes" : "bdw-marks: no");
	if (argc > 1 && !gFile) { fflush(stdout); usleep(5000000); }          // bdw-marks stay: the test harness looks once a second which file a running program is; all four programs together live shorter than that
	return !good;
}
