// SPDX-License-Identifier: MIT
// What did the firmware set on a Broadwell (HD 6000) with a laptop panel? ONLY READS: the registers are mapped without the right to
// write, nothing is bound, unbound or reset. Root, from a Linux started with module_blacklist=i915 and nomodeset, else i915's
// settings are what is printed.
//   c++ -std=gnu++17 -O2 -I.. bdw_look.cpp ../idisp.cpp ../idisp_edid.cpp ../idisp_gen9.cpp ../idisp_panel.cpp -o bdw_look
//   bdw_look [look|probe|rest] [/sys/bus/pci/devices/0000:00:02.0]     (one line for a machine without a compiler: add -static)
// look   prints the registers.   probe  also lets the driver's own idProbe look at the chip; a write it tried would end the program.
// rest   prints only what the first look left out: the pipe's power saving, what the light counts in, AUX, and VT-d's unit.
// The folder can be a made-up one (bdw_look_test.py); a file 'vtd' in it stands for /dev/mem.
// Register names, places and meanings: Linux's i915 as OpenBSD carries it (MIT, notice in idisp.cpp).
#include "../idisp.h"
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static const volatile uint32_t *mmio;
static uint32_t rd(uint32_t a) { return mmio[a / 4]; }
static uint32_t show(const char *name, uint32_t a) { const uint32_t v = rd(a); printf("  %-22s %05x = %08x\n", name, a, v); fflush(stdout); return v; }
[[noreturn]] static void stop(const char *why) { printf("STOP: %s\n", why); exit(1); }

static void say(void *, const char *f, ...) { va_list a; va_start(a, f); printf("  driver: "); vprintf(f, a); puts(""); va_end(a); }

static uint32_t number(const std::string &file)
{
	char b[32] = {};
	const int f = open(file.c_str(), O_RDONLY | O_CLOEXEC);
	if (f < 0 || read(f, b, sizeof b - 1) <= 0) stop("a file of the device can't be read (root? right folder?)");
	close(f);
	return (uint32_t)strtoul(b, nullptr, 16);
}

// The graphics' own VT-d unit, named by the chip itself. Linux may refuse the page (kernel lockdown, STRICT_DEVMEM): then it says so
static void vtd(const std::string &dir)
{
	const uint32_t lo = show("GFXVTBAR", 0x145400), hi = show("GFXVTBAR high", 0x145404);
	if (lo == ~0u || !(lo & 1) || hi || lo >> 20 != 0xFED) { puts("  = no VT-d unit for the graphics at a place we would believe"); return; }
	const std::string mine = dir + "/vtd";
	const bool made = !access(mine.c_str(), F_OK);
	const int f = open(made ? mine.c_str() : "/dev/mem", O_RDONLY | O_SYNC | O_CLOEXEC);
	void *p = f < 0 ? MAP_FAILED : mmap(nullptr, 4096, PROT_READ, MAP_SHARED, f, made ? 0 : (off_t)(lo & ~4095u));
	if (p == MAP_FAILED) { puts("  = its registers can't be mapped on this Linux: not read"); return; }
	const volatile uint32_t *u = (const volatile uint32_t *)p;
	const uint32_t st = u[7];
	printf("  VT-d version %08x, abilities %08x %08x, status %08x\n  = it %s\n", u[0], u[3], u[2], st, st == ~0u ? "doesn't answer" : st >> 31 ? "TRANSLATES" : "doesn't translate");
}

static void rest(const std::string &dir)
{
	puts("what the first look left out");
	const uint32_t ips = show("IPS_CTL", 0x43408), step = show("SOUTH_CHICKEN2", 0xC2004), raw = show("PCH_RAWCLK_FREQ", 0xC6204), aux = show("DDI_AUX_CTL A", 0x64010);
	const uint32_t p2 = show("BLC_PWM_PCH_CTL2", 0xC8254);
	printf("  = the pipe's power saving (IPS) is %s\n", ips >> 31 ? "ON: the driver won't switch the panel" : "off");
	const uint32_t each = step >> 5 & 1 ? 16 : 128;
	printf("  = the light counts in %u clocks of 24 MHz (bit 5 %s): %u Hz\n", each, step >> 5 & 1 ? "set" : "not set", p2 >> 16 ? 24000000 / each / (p2 >> 16) : 0);
	printf("  = AUX divider last used %u (the driver takes 338), the PCH's clock register says %u\n", aux & 0x7ff, raw & 0x3ff);
	vtd(dir);
}

int main(int argc, char **argv)
{
	const std::string mode = argc > 1 ? argv[1] : "look";
	if (argc > 3 || (mode != "look" && mode != "probe" && mode != "rest")) stop("usage: bdw_look [look|probe|rest] [folder of the device]");
	const std::string dir = argc > 2 ? argv[2] : "/sys/bus/pci/devices/0000:00:02.0";
	const uint32_t vendor = number(dir + "/vendor"), device = number(dir + "/device");
	printf("bdw_look 1, reads only: %04x:%04x\n", vendor, device);
	if (vendor != 0x8086 || device != 0x1626) stop("not an HD 6000 (8086:1626)");
	char link[256];
	const ssize_t n = readlink((dir + "/driver").c_str(), link, sizeof link - 1);
	if (n > 0) { link[n] = 0; const char *s = strrchr(link, '/'); printf("NOTE: driver %s is bound: this may not be the firmware's state\n", s ? s + 1 : link); }

	uint8_t cfg[0x60] = {};
	int f = open((dir + "/config").c_str(), O_RDONLY | O_CLOEXEC);
	if (f < 0 || pread(f, cfg, sizeof cfg, 0) != (ssize_t)sizeof cfg) stop("no configuration space (root?)");
	close(f);
	auto word = [&](int at) { return cfg[at] | (uint32_t)cfg[at + 1] << 8 | (uint32_t)cfg[at + 2] << 16 | (uint32_t)cfg[at + 3] << 24; };
	const uint32_t ggc = word(0x50) & 0xffff, ggms = ggc >> 6 & 3;
	printf("config: command %04x, revision %02x, BAR0 %08x, BAR2 %08x, GGC %04x (GTT %u MB, stolen code %02x), BDSM %08x\n",
	       word(4) & 0xffff, cfg[8], word(0x10), word(0x18), ggc, ggms ? 1u << ggms : 0, ggc >> 8, word(0x5C));
	if (!(cfg[4] & 2)) stop("the device's memory is switched off (command bit 1)");

	f = open((dir + "/resource0").c_str(), O_RDONLY | O_CLOEXEC);
	struct stat st;
	if (f < 0 || fstat(f, &st)) stop("the registers can't be opened (root? kernel lockdown?)");
	if (st.st_size < 16 << 20) stop("the registers are smaller than 16 MB");
	void *p = mmap(nullptr, (size_t)st.st_size, PROT_READ, MAP_SHARED, f, 0);
	if (p == MAP_FAILED) stop("the registers can't be mapped");
	mmio = (const volatile uint32_t *)p;

	puts("clocks and power");
	const uint32_t lcpll = show("LCPLL_CTL", 0x130040);
	if (lcpll == ~0u) stop("the chip doesn't answer (all ones)");
	const uint32_t fuse = show("FUSE_STRAP", 0x42014);
	const bool clock = (lcpll & (3u << 30 | 1u << 21)) == 1u << 30;
	if (clock) printf("  display clock %u kHz\n", idBdwCdclk(lcpll, fuse));
	else puts("  display clock: NOT from a locked LCPLL");
	if (mode == "rest") {
		if (!clock) stop("no display clock: the pipe's power saving is not read");
		rest(dir);
		puts("END");
		return 0;
	}
	const uint32_t well = show("PWR_WELL_CTL (driver)", 0x45404);
	show("PWR_WELL_CTL (bios)", 0x45400);
	show("SSKPD", 0x145D10); show("SSKPD high", 0x145D14);
	show("WRPLL_CTL1", 0x46040); show("WRPLL_CTL2", 0x46060); show("SPLL_CTL", 0x46020);
	static const char *const sel[8] = {"LCPLL 2700", "LCPLL 1350", "LCPLL 810", "SPLL", "WRPLL1", "WRPLL2", "?", "none"};
	uint32_t clk[5];
	for (uint32_t i = 0; i < 5; i++) { clk[i] = show("PORT_CLK_SEL", 0x46100 + 4 * i); printf("    port %c: %s\n", 'A' + (int)i, sel[clk[i] >> 29]); }

	puts("panel power and light (PCH)");
	const uint32_t ppStat = show("PP_STATUS", 0xC7200);
	show("PP_CONTROL", 0xC7204);
	const uint32_t on = show("PP_ON_DELAYS", 0xC7208), off = show("PP_OFF_DELAYS", 0xC720C), div = show("PP_DIVISOR", 0xC7210);
	printf("  panel %s, sequence %u, state %u; delays: up %u, light on %u, light off %u, down %u (x 0.1 ms), cycle %u (x 100 ms, plus 1)\n",
	       ppStat >> 31 ? "on" : "OFF", ppStat >> 28 & 3, ppStat & 15, on >> 16 & 0x1fff, on & 0x1fff, off & 0x1fff, off >> 16 & 0x1fff, div & 31);
	const uint32_t p1 = show("BLC_PWM_PCH_CTL1", 0xC8250), p2 = show("BLC_PWM_PCH_CTL2", 0xC8254);
	const uint32_t c2 = show("BLC_PWM_CPU_CTL2", 0x48250), c1 = show("BLC_PWM_CPU_CTL", 0x48254);
	printf("  light: PCH %s%s, period %u, on for %u; CPU %s, value %u\n", p1 >> 31 ? "on" : "off", p1 >> 30 & 1 ? ", override" : "", p2 >> 16, p2 & 0xffff, c2 >> 31 ? "on" : "off", c1 & 0xffff);
	show("SOUTH_CHICKEN1", 0xC2000); show("SOUTH_DSPCLK_GATE_D", 0xC2020);
	const uint32_t strap = show("SFUSE_STRAP", 0xC2014);
	printf("  ports wired up:%s%s%s\n", strap & 4 ? " B" : "", strap & 2 ? " C" : "", strap & 1 ? " D" : "");
	show("SDEISR", 0xC4000); show("SHOTPLUG_CTL", 0xC4030);

	puts("interrupts");
	show("MASTER_IRQ", 0x44200);
	show("DE_PORT IMR", 0x44444); show("DE_PORT IER", 0x4444C);

	// reading a pipe or port whose clock or power is off can hang the machine: asked for first
	const bool others = well >> 30 & 1;
	printf("ports, transcoders, pipes%s\n", others ? "" : " (the power well is off: only the panel's)");
	if (!clock) stop("no display clock: pipes and ports are not read");
	uint32_t running = 0;
	for (uint32_t t = 0; t < 4; t++) {
		static const uint32_t order[4] = {3, 0, 1, 2};
		const uint32_t tr = order[t], to = tr == 3 ? 0xF000 : tr * 0x1000;
		if (tr != 3 && !others) continue;
		printf(" transcoder %s\n", tr == 3 ? "eDP" : tr == 0 ? "A" : tr == 1 ? "B" : "C");
		const uint32_t func = show("DDI_FUNC_CTL", 0x60400 + to);
		if (!(func >> 31)) continue;
		const uint32_t port = tr == 3 ? 0 : func >> 28 & 7;
		if (port > 4 || clk[port] >> 29 == 7) { puts("  its port has no clock: not read further"); continue; }
		const uint32_t conf = show("TRANSCONF", 0x70008 + to);
		if (!(conf >> 31)) continue;
		running++;
		const uint32_t in = func >> 12 & 7, pipe = tr < 3 ? tr : in == 5 ? 1 : in == 6 ? 2 : 0, po = pipe * 0x1000, pf = pipe * 0x800;
		if (pipe && !others) { puts("  its pipe has no power: not read further"); continue; }
		static const struct { const char *name; uint32_t reg; } T[] = {
			{"HTOTAL", 0x60000}, {"HBLANK", 0x60004}, {"HSYNC", 0x60008}, {"VTOTAL", 0x6000C}, {"VBLANK", 0x60010}, {"VSYNC", 0x60014},
			{"MULT", 0x6002C}, {"DATA_M1", 0x60030}, {"DATA_N1", 0x60034}, {"DATA_M2", 0x60038}, {"DATA_N2", 0x6003C},
			{"LINK_M1", 0x60040}, {"LINK_N1", 0x60044}, {"LINK_M2", 0x60048}, {"LINK_N2", 0x6004C}, {"MSA_MISC", 0x60410}};
		static const struct { const char *name; uint32_t reg; } P[] = {
			{"PIPESRC", 0x6001C}, {"PIPE_MISC", 0x70030}, {"PLANE_CTL", 0x70180}, {"PLANE_LINOFF", 0x70184}, {"PLANE_STRIDE", 0x70188},
			{"PLANE_SURF", 0x7019C}, {"PLANE_OFFSET", 0x701A4}, {"PLANE_SURFLIVE", 0x701AC}, {"CURSOR_CTL", 0x70080}, {"SPRITE_CTL", 0x70280}, {"GAMMA_MODE", 0x4A480}};
		uint32_t tv[16], pv[11];
		for (int i = 0; i < 16; i++) tv[i] = show(T[i].name, T[i].reg + to);
		for (int i = 0; i < 11; i++) pv[i] = show(P[i].name, P[i].reg + (P[i].reg == 0x4A480 ? pf : po));
		show("PF_CTL", 0x68080 + pf); show("PF_WIN_POS", 0x68070 + pf); show("PF_WIN_SIZE", 0x68074 + pf);
		show("DE_PIPE IMR", 0x44404 + 0x10 * pipe); show("DE_PIPE IIR", 0x44408 + 0x10 * pipe); show("DE_PIPE IER", 0x4440C + 0x10 * pipe);
		show("WM_PIPE", pipe == 2 ? 0x45200 : 0x45100 + 4 * pipe); show("WM_LINETIME", 0x45270 + 4 * pipe);
		const uint32_t buf = show("DDI_BUF_CTL", 0x64000 + 0x100 * port), tp = show("DP_TP_CTL", 0x64040 + 0x100 * port);
		static const uint32_t bpcOf[8] = {8, 10, 6, 12, 0, 0, 0, 0}, rate[3] = {540000, 270000, 162000};
		const uint32_t s = clk[port] >> 29, kHz = s < 3 ? rate[s] : 0, lanes = (func >> 1 & 7) + 1;
		printf("  = pipe %c, port %c, mode %u, %u lanes at %u kHz, %u bpc (pipe: code %u, dither %u), level %u, training pattern bits %u\n", 'A' + (int)pipe, 'A' + (int)port, func >> 24 & 7,
		       lanes, kHz, bpcOf[func >> 20 & 7], pv[1] >> 5 & 7, pv[1] >> 4 & 1, buf >> 24 & 15, tp >> 8 & 7);
		const uint32_t ht = (tv[0] >> 16) + 1, vt = (tv[3] >> 16) + 1, pclk = tv[12] ? (uint32_t)((uint64_t)kHz * tv[11] / tv[12]) : 0;
		printf("  = %ux%u in %ux%u, %u kHz, %u mHz\n", (tv[0] & 0x1fff) + 1, (tv[3] & 0x1fff) + 1, ht, vt, pclk, (uint32_t)((uint64_t)pclk * 1000000 / ((uint64_t)ht * vt)));
		const uint32_t f0 = rd(0x70040 + po);
		usleep(200000);
		const uint32_t f1 = rd(0x70040 + po);
		printf("  = frame counter %u, %u pictures in 0.2 s\n", f1, f1 - f0);
		if (tr == 3) { const uint32_t c = show("PSR_CTL", 0x6F800), e = show("PSR_STATUS", 0x6F840); printf("  = self refresh %s, state %u\n", c >> 31 ? "ON" : "off", e >> 29); }
		printf("  buffer table of port %c:", 'A' + (int)port);
		for (uint32_t i = 0; i < 20; i++) printf("%s%08x", i % 4 ? " " : "\n    ", rd(0x64E00 + 0x60 * port + 4 * i));
		puts("");
		// the entries behind the picture: 8 bytes each, in the upper half
		const uint32_t size = (pv[4] & ~63u) * ((tv[3] & 0x1fff) + 1), first = pv[5] >> 12, count = (size + 4095) / 4096, room = ggms ? (1u << ggms << 20) / 8 : 0;
		uint32_t bad = 0, breaks = 0, flags = 0;
		uint64_t last = 0, e0 = 0;
		for (uint32_t i = 0; i < count && first + i < room; i++) {
			const uint32_t at = (uint32_t)(st.st_size / 2) + (first + i) * 8;
			const uint64_t e = rd(at) | (uint64_t)rd(at + 4) << 32, pa = e & 0x7ffffff000ull;
			if (!i) e0 = e;
			bad += !(e & 1);
			breaks += i && pa != last + 4096;
			flags |= (uint32_t)e & 0xfff;
			last = pa;
		}
		printf("  = picture: %u entries from %u of %u, first %016llx, %u not valid, %u jumps, low bits seen %03x\n", count, first, room, (unsigned long long)e0, bad, breaks, flags);
	}
	for (uint32_t i = 0; i < 3; i++) show("WM_LP", 0x45108 + 4 * i);
	printf("%u pipes running\n", running);
	if (mode == "probe") {
		static IDisp d;
		d.io.rd = [](void *, uint32_t r) { return rd(r); };
		d.io.wr = [](void *, uint32_t r, uint32_t v) { printf("the driver wanted to write %08x to %05x\n", v, r); stop("a write while looking"); };
		d.io.delay = [](void *, uint32_t us) { usleep(us); };
		d.io.log = say;
		d.gen = kIDHaswell;
		d.bdw = true;
		const bool ok = idProbe(&d);
		printf("idProbe: %s", ok ? "takes it" : "finds no running output\n");
		if (ok) printf(", pipe %c, transcoder %d, port %c, link kind %d, %ux%u, clock %u kHz, sets modes: %s\n", 'A' + d.pipe, d.trans, 'A' + d.ddi, d.link,
		               d.fwMode.hActive, d.fwMode.vActive, d.cdclkKHz, idCanSetModes(&d) ? "yes" : "no");
	}
	puts("END");
	return 0;
}
