// bdw-ask: does the engine of AnathemaBDW work? For tests/qemu's simulated chip, which runs commands but no shaders; as root, booted with anbdw3d=1 anbdw3dclient=1. SPDX-License-Identifier: MIT
// The engine is for one program until the driver starts anew (hgtOpen), so the jobs come from one that stays: the first `bdw-ask` leaves it behind, every other asks it through a file.
// "bdw-ask marks", with the build for bdw-marks: there the second program must get in.
// Exit 0: two connections in turn wrote what they should (each change between them needs the clearing job), and nobody else gets in: the asking program itself was refused.
#include <stdint.h>
#include "../../NVClean/src/uapi/AnathemaGPU.h"
extern "C" {
#include <mach/mach.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
typedef mach_port_t io_object_t;
void *IOServiceMatching(const char *name);
io_object_t IOServiceGetMatchingService(mach_port_t, void *);
kern_return_t IOServiceOpen(io_object_t, mach_port_t, uint32_t, io_object_t *);
kern_return_t IOServiceClose(io_object_t);
kern_return_t IOObjectRelease(io_object_t);
kern_return_t IOConnectCallMethod(mach_port_t, uint32_t, const uint64_t *, uint32_t, const void *, size_t, uint64_t *, uint32_t *, void *, size_t *);
kern_return_t IOConnectMapMemory64(io_object_t, uint32_t, mach_port_t, uint64_t *, uint64_t *, uint32_t);
uid_t geteuid(void); int kill(pid_t, int); int dup2(int, int); uint32_t arc4random(void);
pid_t fork(void); pid_t setsid(void); int usleep(unsigned); int rename(const char *, const char *); int unlink(const char *);
}
#ifndef O_TRUNC
#define O_TRUNC 0x400
#endif
static const char *kAsk = "/var/run/bdw.ask", *kSay = "/var/run/bdw.say", *kPid = "/var/run/bdw.pid";
enum { WORDS = 200, STORE_DW = 0x20 << 23 | 2, BATCH_END = 0x0a << 23 };
static char why[200];
struct Conn { io_object_t c; uint32_t channel; uint64_t sync, point; uint32_t *cmd; volatile uint32_t *data; };
static uint32_t call(Conn &k, uint32_t sel, const void *si, size_t sil, void *so = nullptr, size_t sol = 0, const uint64_t *in = nullptr, uint32_t nin = 0, uint64_t *out = nullptr, uint32_t nout = 0)
{
	uint32_t n = nout; size_t l = sol;
	return (uint32_t)IOConnectCallMethod(k.c, sel, in, nin, si, sil, out, out ? &n : nullptr, so, so ? &l : nullptr);
}
#define MUST(x) do { uint32_t e_ = (x); if (e_) { snprintf(why, sizeof why, "line %d: 0x%x", __LINE__, e_); return false; } } while (0)
static uint32_t attach(io_object_t *c)
{
	io_object_t s = IOServiceGetMatchingService(0, IOServiceMatching("AnathemaBDWGPU"));
	if (!s) return 1;
	uint32_t e = (uint32_t)IOServiceOpen(s, mach_task_self(), AGPU_CLIENT_TYPE, c);
	IOObjectRelease(s);
	return e;
}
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
	const uint64_t zero = 0;
	MUST(attach(&k.c));
	agpu_vm_init vi = {1ull << 30, 1 << 20}; MUST(call(k, AGPU_VM_INIT, &vi, sizeof vi));
	agpu_channel_alloc ca; memset(&ca, 0, sizeof ca); ca.tt_ctxdma_handle = AGPU_ENGINE_RUNLIST_GR; MUST(call(k, AGPU_CHANNEL_ALLOC, &ca, sizeof ca, &ca, sizeof ca));
	k.channel = (uint32_t)ca.channel;
	MUST(call(k, AGPU_SYNC_CREATE, nullptr, 0, nullptr, 0, &zero, 1, &k.sync, 1));
	return bo(k, 0x10000, &k.cmd) && bo(k, 0x400000, (uint32_t **)(uintptr_t)&k.data);
}
static bool job(Conn &k, uint32_t seed)
{
	uint32_t *p = k.cmd;
	for (uint32_t i = 0; i < WORDS; i++) { *p++ = STORE_DW; *p++ = 0x400000 + i * 4; *p++ = 0; *p++ = seed + i; }       // Broadwell: the address before its high half
	*p++ = BATCH_END; *p++ = 0;
	agpu_exec_push push = {0x10000, (uint32_t)((char *)p - (char *)k.cmd), 0}; agpu_sync sig = {AGPU_SYNC_TIMELINE, (uint32_t)k.sync, k.point + 1};
	agpu_exec e; memset(&e, 0, sizeof e); e.channel = k.channel; e.push_count = 1; e.push_ptr = (uint64_t)&push; e.sig_count = 1; e.sig_ptr = (uint64_t)&sig;
	MUST(call(k, AGPU_EXEC, &e, sizeof e));
	k.point++;
	uint64_t first = 0; struct { agpu_sync_wait w; agpu_sync_point p; } w = {{5000000000ull, AGPU_SYNC_WAIT_ALL, 1}, {(uint32_t)k.sync, 0, k.point}};
	MUST(call(k, AGPU_SYNC_WAIT, &w, sizeof w, nullptr, 0, nullptr, 0, &first, 1));
	for (uint32_t i = 0; i < WORDS; i++) if (k.data[i] != seed + i) { snprintf(why, sizeof why, "word %u is %x, not %x", i, k.data[i], seed + i); return false; }
	return true;
}
static Conn two[2];
static uint32_t seed;
static bool round(int jobs)
{
	for (int i = 0; i < jobs; i++) if (!job(two[i & 1], seed += 0x1000)) return false;
	return true;
}
static void drop() { for (Conn &k : two) { if (k.c) IOServiceClose(k.c); k = Conn{}; } }
static void put(const char *name, const char *text)
{
	char t[64]; snprintf(t, sizeof t, "%s.new", name);
	int f = open(t, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (f < 0) return;
	if (write(f, text, strlen(text))) {}
	close(f); rename(t, name);
}
static bool get(const char *name, char *to, size_t n)
{
	int f = open(name, O_RDONLY); if (f < 0) return false;
	long l = read(f, to, n - 1); close(f); to[l > 0 ? l : 0] = 0; return l > 0;
}
static void serve()
{
	char last[64] = "", now[64], out[400];
	for (;;) {
		if (get(kAsk, now, sizeof now) && strcmp(now, last)) {
			strcpy(last, now);
			bool ok = two[1].cmd && round(40);
			if (!ok) { char before[200]; strcpy(before, two[1].cmd ? why : "not open yet"); drop(); ok = open1(two[0]) && open1(two[1]) && round(40); if (!ok) drop(); snprintf(out, sizeof out, "%s %d opened anew (%s) %s", now, ok, before, ok ? "" : why); }
			else snprintf(out, sizeof out, "%s 1 40 jobs", now);
			put(kSay, out);
		}
		usleep(20000);
	}
}
int main(int argc, char **argv)
{
	char id[64], said[400], pid[32];
	if (geteuid()) { printf("as root\n"); return 2; }
	if (!get(kPid, pid, sizeof pid) || kill(atoi(pid), 0)) {
		unlink(kAsk); unlink(kSay);
		pid_t c = fork();
		if (!c) { setsid(); int f = open("/dev/null", O_RDWR); for (int i = 0; i < 3; i++) dup2(f, i); serve(); }
		snprintf(pid, sizeof pid, "%d", c); put(kPid, pid);
	}
	snprintf(id, sizeof id, "%d.%u", getpid(), arc4random()); put(kAsk, id);
	for (int i = 0; i < 1000; i++) {
		usleep(20000);
		if (!get(kSay, said, sizeof said) || strncmp(said, id, strlen(id))) continue;
		const char *r = said + strlen(id) + 1;
		if (*r != '1') { printf("no: %s\n", r + 2); return 1; }
		io_object_t c = 0; const uint32_t e = attach(&c);
		Conn k = {}; k.c = c;
		agpu_vm_init vi = {1ull << 30, 1 << 20};
		const uint32_t v = e ? e : call(k, AGPU_VM_INIT, &vi, sizeof vi);          // the engine is asked for a place only here
		if (argc > 1 && !strcmp(argv[1], "marks")) { printf("%s: %s; a second program %s: 0x%x\n", v ? "no" : "yes", r + 2, v ? "is refused" : "gets in, as only the marks build lets it", v); return v ? 3 : 0; }
		if (!v) { printf("no: a second program got in\n"); return 3; }
		printf("yes: %s; a second program is refused: 0x%x\n", r + 2, v);
		return 0;
	}
	printf("no: no answer in 20 s\n"); return 1;
}
