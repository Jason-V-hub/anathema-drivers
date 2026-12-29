// bdw-look: prints the state of the 3D engine of an Intel HD 6000 (8086:1626) under Linux, before AnathemaBDW runs on it for the first time. IT ONLY READS.
// Why it can't write: the PCI files are opened O_RDONLY and mapped PROT_READ, so the kernel and the processor refuse a store (`--prove` tries one and must die of it).
// It never asks for forcewake either: that is a write to 0xa188. Registers below 0x40000 sleep with the engine (Linux v4.9, intel_uncore.c:580), so they are read only in a moment in
// which the chip says by itself that it is awake: forcewake held by somebody (0x130044 bit 0) or render standby state RC0 (0x138060 bits 0-2 = 0). If that doesn't come within 3 s
// they are left out ("asleep"). None of the registers here changes by being read, and 0x101008 and its neighbours (flush of the global table) are not touched.
// It doesn't switch the card on: memory decoding off, or not in power state D0, ends it before anything is mapped.
//   cc -O2 -static -o bdw-look bdw-look.c;  sudo ./bdw-look [--card 0000:00:02.0] [--prove]
// SPDX-License-Identifier: MIT
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { ACK = 0x130044, CORE = 0x138060, GT_END = 0x40000, BAR = 16 << 20, GSM = 8 << 20 };
static const struct { uint32_t at; const char *name; } always[] = {
	{0x130040, "LCPLL_CTL: bit 30 locked, bit 31 off"}, {ACK, "forcewake's answer: bit 0 held"}, {0x13805c, "thread status, bits 0-2"}, {CORE, "core status: bits 0-2 0 awake, 2 RC3, 3 RC6"},
	{0x145998, "RP_STATE_CAP: clock steps, bits 0-7 highest"}, {0x101000, "TILECTL: bit 0 swizzles"},
	{0x44200, "master interrupt"}, {0x44300, "GT0 ISR"}, {0x44304, "GT0 IMR"}, {0x44308, "GT0 IIR"}, {0x4430c, "GT0 IER"},
}, gt[] = {
	{0x9120, "FUSE2: bits 25-27 slices (3), 21-23 subslices off (0)"}, {0x9134, "units off, slice 0 and 1"}, {0x9138, "units off, slice 1 (low half 0)"}, {0x913c, "units off, slice 2"},
	{0x40e0, "PAT low"}, {0x40e4, "PAT high"}, {0x2030, "ring tail"}, {0x2034, "ring head"}, {0x2038, "ring start"}, {0x203c, "ring control: bit 0 on"},
	{0x2080, "status page"}, {0x229c, "GFX_MODE"}, {0x209c, "MI_MODE: bit 9 idle, 8 stop"}, {0x20a8, "ring IMR"}, {0x20c0, "INSTPM"}, {0x20d0, "reset request"}, {0x941c, "GDRST"},
	{0x2270, "PDP0 low"}, {0x2274, "PDP0 high"}, {0x2074, "ACTHD"}, {0x2068, "IPEHR"}, {0x4094, "fault"}, {0x40a0, "error"},
	{0x206c, "INSTDONE"}, {0x7100, "SC_INSTDONE"}, {0xe160, "sampler INSTDONE"}, {0xe164, "row INSTDONE"},
	{0x7000, "CACHE_MODE_0"}, {0x7004, "CACHE_MODE_1"}, {0x7008, "GT_MODE"}, {0x7034, "L3CNTLREG"}, {0x7300, "HDC_CHICKEN0"}, {0xe4f0, "ROW_CHICKEN"}, {0xe4f4, "ROW_CHICKEN2"}, {0xe184, "HALF_SLICE_CHICKEN3"},
	{0xa008, "clock asked for"}, {0xa01c, "clock now (RPSTAT1)"}, {0xa024, "RP_CONTROL"}, {0xa090, "RC_CONTROL"}, {0xa094, "RC_STATE"}, {0xa188, "forcewake request (read back)"},
};
static const volatile uint32_t *bar;
static uint32_t rd(uint32_t a) { return bar[a / 4]; }
static int awake(void) { const uint32_t a = rd(ACK), c = rd(CORE); return a != ~0u && c != ~0u && (a & 1 || !(c & 7)); }
static int text(const char *card, const char *file, char *to, size_t n)
{
	char p[256]; snprintf(p, sizeof p, "/sys/bus/pci/devices/%s/%s", card, file);
	int f = open(p, O_RDONLY | O_CLOEXEC); ssize_t k = f < 0 ? -1 : read(f, to, n - 1);
	if (f >= 0) close(f);
	if (k < 0) return -1;
	to[k] = 0; to[strcspn(to, "\n")] = 0;
	return 0;
}
int main(int argc, char **argv)
{
	const char *card = "0000:00:02.0"; int prove = 0;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--prove")) prove = 1;
		else if (!strcmp(argv[i], "--card") && i + 1 < argc && !strchr(argv[i + 1], '/')) card = argv[++i];
		else { fprintf(stderr, "bdw-look [--card 0000:00:02.0] [--prove]\n"); return 2; }
	}
	char p[256], s[64]; uint8_t c[256] = {0};
	snprintf(p, sizeof p, "/sys/bus/pci/devices/%s/config", card);
	int f = open(p, O_RDONLY | O_CLOEXEC); const ssize_t k = f < 0 ? -1 : read(f, c, sizeof c);
	if (f >= 0) close(f);
	if (k < 64) { fprintf(stderr, "no card %s: %s\n", card, strerror(errno)); return 1; }
	const uint32_t id = c[0] | c[1] << 8 | c[2] << 16 | (uint32_t)c[3] << 24;
	if (id != 0x16268086) { fprintf(stderr, "%s is %04x:%04x, not 8086:1626: not touched\n", card, id & 0xffff, id >> 16); return 1; }
	char drv[256] = "none"; snprintf(p, sizeof p, "/sys/bus/pci/devices/%s/driver", card);
	{ ssize_t n = readlink(p, drv, sizeof drv - 1); if (n > 0) drv[n] = 0; else strcpy(drv, "none"); }
	const char *d = strrchr(drv, '/'); printf("card %s, revision %02x, command %02x%02x, Linux driver: %s\n", card, c[8], c[5], c[4], d ? d + 1 : drv);
	if (k == 256) printf("config 50 %02x%02x, 5c %02x%02x%02x%02x\n", c[0x51], c[0x50], c[0x5f], c[0x5e], c[0x5d], c[0x5c]);
	if (!(c[4] & 2)) { fprintf(stderr, "its memory is switched off: not touched\n"); return 1; }
	if (!text(card, "power_state", s, sizeof s) && strcmp(s, "D0") && strcmp(s, "unknown")) { fprintf(stderr, "it is in power state %s: not touched\n", s); return 1; }
	if (!text(card, "power/runtime_status", s, sizeof s) && !strncmp(s, "suspend", 7)) { fprintf(stderr, "Linux has suspended it: not touched\n"); return 1; }
	snprintf(p, sizeof p, "/sys/bus/pci/devices/%s/resource0", card);
	f = open(p, O_RDONLY | O_CLOEXEC);
	void *m = f < 0 ? MAP_FAILED : mmap(NULL, BAR, PROT_READ, MAP_SHARED, f, 0);
	if (m == MAP_FAILED) { fprintf(stderr, "registers can't be mapped: %s (root? a kernel in lockdown, or strict about a driver's memory?)\n", strerror(errno)); return 1; }
	bar = m;
	if (prove) {                                        // in a child: a store must end it before it reaches the chip. FENCE 31's high half would be the target: the driver never reads it
		const int more = mprotect(m, 4096, PROT_READ | PROT_WRITE);
		if (!more) { fprintf(stderr, "PROOF FAILED: the mapping can be made writable\n"); return 1; }
		fflush(stdout);
		const pid_t kid = fork(); int st = 0;
		if (!kid) { *(volatile uint32_t *)((char *)m + 0x1000fc) = 0; _exit(0); }
		if (kid < 0 || waitpid(kid, &st, 0) != kid || !WIFSIGNALED(st) || WTERMSIG(st) != SIGSEGV) { fprintf(stderr, "PROOF FAILED: a store wasn't refused\n"); return 1; }
		puts("proof: a store into the registers is refused by the processor, and the mapping can't be made writable");
	}
	if (rd(0x130040) == ~0u && rd(ACK) == ~0u) { fprintf(stderr, "every register reads ones: the chip doesn't answer\n"); return 1; }
	for (unsigned i = 0; i < sizeof always / sizeof *always; i++) printf("%06x %08x  %s\n", always[i].at, rd(always[i].at), always[i].name);
	const struct timespec ms = {0, 1000000};
	int on = awake();
	for (int i = 0; !on && i < 3000; i++) { nanosleep(&ms, NULL); on = awake(); }
	if (!on) puts("the engine sleeps: registers below 040000 not read (somebody has to draw meanwhile, or start Linux with i915.enable_rc6=0 or nomodeset)");
	else for (unsigned i = 0; i < sizeof gt / sizeof *gt; i++) {
		const int before = awake(); const uint32_t v = before ? rd(gt[i].at) : 0; const int after = awake();
		if (before && after) printf("%06x %08x  %s\n", gt[i].at, v, gt[i].name); else printf("%06x asleep    %s\n", gt[i].at, gt[i].name);
	}
	// The global table: which parts are in use. The driver takes entries above the aperture's end (its size: PCI region 2) and leaves the rest
	const volatile uint64_t *g = (const volatile uint64_t *)(bar + GSM / 4);
	uint64_t run = 0; unsigned from = 0, runs = 0;
	for (unsigned i = 0; i <= (GSM / 8); i++) {
		const uint64_t e = i < GSM / 8 ? g[i] : ~0ull, kind = i < GSM / 8 ? (e & 1 ? 1 : 2) : 3;
		if (i && kind != run) { if (runs++ < 24) printf("table %05x-%05x %s, first %016llx, last %016llx\n", from, i - 1, run == 1 ? "present" : "empty  ", (unsigned long long)g[from], (unsigned long long)g[i - 1]); from = i; }
		run = kind;
	}
	if (runs > 24) printf("table: %u parts in all\n", runs);
	const uint32_t f2 = rd(ACK) == ~0u ? 0 : on && awake() ? rd(0x9120) : 0;
	if (f2) printf("fuses: %s\n", (f2 >> 25 & 7) == 3 && !(f2 >> 21 & 7) && !rd(0x9134) && !(rd(0x9138) & 0xffff) ? "48 units, as AnathemaBDW wants them" : "NOT the 48 units that AnathemaBDW wants: it won't start");
	return 0;
}
