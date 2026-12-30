// first-ask: the first jobs of an ordinary program on the chip: commands only, no shader. SPDX-License-Identifier: MIT
// AnathemaBDW or AnathemaHSW, whichever is there, booted with ...client=3, best with ...desk=2. As the user logged in at the machine, not as root.
// Two connections in turn, 200 words each time, every word looked at; then a second program does the same while the first one's connections stay open, then the first once more:
// each change needs the clearing between programs. Exit 0: all words right; 1: not; 2: called wrongly or no driver. PLANT=1 in the environment expects one word wrongly.
#include <stdint.h>
#include "../../NVClean/src/uapi/AnathemaGPU.h"
extern "C" {
#include <mach/mach.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
int execv(const char *, char *const *);          // not in the free headers
typedef mach_port_t io_object_t;
void *IOServiceMatching(const char *name);
io_object_t IOServiceGetMatchingService(mach_port_t, void *);
kern_return_t IOServiceOpen(io_object_t, mach_port_t, uint32_t, io_object_t *);
kern_return_t IOConnectCallMethod(mach_port_t, uint32_t, const uint64_t *, uint32_t, const void *, size_t, uint64_t *, uint32_t *, void *, size_t *);
kern_return_t IOConnectMapMemory64(io_object_t, uint32_t, mach_port_t, uint64_t *, uint64_t *, uint32_t);
uid_t geteuid(void); pid_t fork(void); pid_t waitpid(pid_t, int *, int);
}
enum { WORDS = 200, STORE_DW = 0x20 << 23 | 2, BATCH_END = 0x0a << 23 };
static bool gen8; static int plant; static io_object_t service;
struct Conn { io_object_t c; uint32_t channel; uint64_t sync, point; uint32_t *cmd; volatile uint32_t *data; };
static uint32_t call(Conn &k, uint32_t sel, const void *si, size_t sil, void *so = nullptr, size_t sol = 0, const uint64_t *in = nullptr, uint32_t nin = 0, uint64_t *out = nullptr, uint32_t nout = 0)
{
	uint32_t n = nout; size_t l = sol;
	return (uint32_t)IOConnectCallMethod(k.c, sel, in, nin, si, sil, out, out ? &n : nullptr, so, so ? &l : nullptr);
}
#define MUST(x) do { uint32_t e_ = (x); if (e_) { printf("line %d: 0x%x\n", __LINE__, e_); return false; } } while (0)
static bool bo(Conn &k, uint32_t va, uint32_t **at)
{
	agpu_bo_new n; memset(&n, 0, sizeof n); n.info.domain = AGPU_BO_DOMAIN_GART | AGPU_BO_DOMAIN_MAPPABLE; n.info.size = 4096;
	uint64_t a = 0, l = 0;
	MUST(call(k, AGPU_BO_NEW, &n, sizeof n, &n, sizeof n));
	MUST((uint32_t)IOConnectMapMemory64(k.c, (uint32_t)n.info.map_handle, mach_task_self(), &a, &l, 1));
	agpu_vm_bind_op o = {AGPU_VM_BIND_OP_MAP, 0, n.info.handle, 0, va, 0, 4096};
	agpu_vm_bind b; memset(&b, 0, sizeof b); b.op_count = 1; b.op_ptr = (uint64_t)&o;
	MUST(call(k, AGPU_VM_BIND, &b, sizeof b));
	*at = (uint32_t *)a;
	return true;
}
static bool open1(Conn &k)
{
	const uint64_t zero = 0; uint32_t *data;
	MUST((uint32_t)IOServiceOpen(service, mach_task_self(), AGPU_CLIENT_TYPE, &k.c));
	agpu_vm_init vi = {1ull << 30, 1 << 20}; MUST(call(k, AGPU_VM_INIT, &vi, sizeof vi));
	agpu_channel_alloc ca; memset(&ca, 0, sizeof ca); ca.tt_ctxdma_handle = AGPU_ENGINE_RUNLIST_GR; MUST(call(k, AGPU_CHANNEL_ALLOC, &ca, sizeof ca, &ca, sizeof ca));
	k.channel = (uint32_t)ca.channel;
	MUST(call(k, AGPU_SYNC_CREATE, nullptr, 0, nullptr, 0, &zero, 1, &k.sync, 1));
	if (!bo(k, 0x10000, &k.cmd) || !bo(k, 0x400000, &data)) return false;
	k.data = data;
	return true;
}
static bool job(Conn &k, uint32_t seed)
{
	uint32_t *p = k.cmd;
	for (uint32_t i = 0; i < WORDS; i++) { const uint32_t at = 0x400000 + i * 4; *p++ = STORE_DW; *p++ = gen8 ? at : 0; *p++ = gen8 ? 0 : at; *p++ = seed + i; }
	*p++ = BATCH_END; *p++ = 0;
	agpu_exec_push push = {0x10000, (uint32_t)((char *)p - (char *)k.cmd), 0}; agpu_sync sig = {AGPU_SYNC_TIMELINE, (uint32_t)k.sync, k.point + 1};
	agpu_exec e; memset(&e, 0, sizeof e); e.channel = k.channel; e.push_count = 1; e.push_ptr = (uint64_t)&push; e.sig_count = 1; e.sig_ptr = (uint64_t)&sig;
	MUST(call(k, AGPU_EXEC, &e, sizeof e));
	k.point++;
	uint64_t first = 0; struct { agpu_sync_wait w; agpu_sync_point p; } w = {{5000000000ull, AGPU_SYNC_WAIT_ALL, 1}, {(uint32_t)k.sync, 0, k.point}};
	MUST(call(k, AGPU_SYNC_WAIT, &w, sizeof w, nullptr, 0, nullptr, 0, &first, 1));
	for (uint32_t i = 0; i < WORDS; i++) { const uint32_t want = seed + i + (plant && i == 77); if (k.data[i] != want) { printf("word %u is %x, not %x\n", i, k.data[i], want); return false; } }
	return true;
}
static uint32_t seed;
static bool turns(Conn *two, int jobs) { for (int i = 0; i < jobs; i++) if (!job(two[i & 1], seed += 0x1000)) return false; return true; }
int main(int argc, char **argv)
{
	setvbuf(stdout, nullptr, 1 /* _IOLBF */, 0);
	plant = getenv("PLANT") != nullptr;
	if (!geteuid()) { printf("not as root: this is about an ordinary program\n"); return 2; }
	gen8 = (service = IOServiceGetMatchingService(0, IOServiceMatching("AnathemaBDWGPU"))) != 0;
	if (!gen8 && !(service = IOServiceGetMatchingService(0, IOServiceMatching("AnathemaHSWGPU")))) { printf("no driver\n"); return 2; }
	Conn mine[2] = {};
	if (argc > 1) seed = 0x40000000;                                            // the second program
	if (!open1(mine[0]) || !open1(mine[1]) || !turns(mine, 40)) return 1;
	if (argc > 1) return 0;
	printf("40 jobs of one program right\n");
	const pid_t c = fork();
	if (!c) { char w[] = "second", *a[] = {argv[0], w, nullptr}; execv(argv[0], a); _exit(3); }        // started anew: a fork has none of its parent's ports, the driver's name among them
	int st = 1;
	if (c < 0 || waitpid(c, &st, 0) != c || st) { printf("the second program: not right\n"); return 1; }
	if (!turns(mine, 40)) return 1;
	printf("40 jobs of a second program and 40 more of the first right\n");
	return 0;
}
