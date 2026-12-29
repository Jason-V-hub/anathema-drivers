// SPDX-License-Identifier: MIT
// The simulated Broadwell of the tests, filled with the registers bdw_look read on a real machine, and a line for every write.
// Half of bdw_dry.sh; the other half is bdw_dry.cpp.
#include "two.h"          // idisp_bdw_two_test.cpp, its main renamed (bdw_dry.sh)
#include <algorithm>
#include <set>

static Two chip;
static std::map<uint32_t, uint32_t> real;        // what was read on the machine
static std::set<uint32_t> differ;
static uint64_t gtt[2];                           // writes to the page table: how many, and the first
static uint32_t slowAux;                          // the panel is silent for so long after its power came, us
static uint64_t t0;

static const struct { uint32_t reg; const char *name; } NAMES[] = {
	{0x41000, "VGA_CONTROL"}, {0x44200, "MASTER_IRQ"}, {0x44404, "PIPE_A_IMR"}, {0x44408, "PIPE_A_IIR"}, {0x4440C, "PIPE_A_IER"}, {0x44414, "PIPE_B_IMR"},
	{0x44418, "PIPE_B_IIR"}, {0x4441C, "PIPE_B_IER"}, {0x44424, "PIPE_C_IMR"}, {0x44428, "PIPE_C_IIR"}, {0x4442C, "PIPE_C_IER"}, {0x44444, "PORT_IMR"}, {0x44448, "PORT_IIR"},
	{0x4444C, "PORT_IER"}, {0x45404, "PWR_WELL_CTL2"}, {0x46040, "WRPLL1"}, {0x46060, "WRPLL2"}, {0x46100, "PORT_CLK_SEL_A"}, {0x46104, "PORT_CLK_SEL_B"}, {0x46108, "PORT_CLK_SEL_C"},
	{0x46144, "TRANS_CLK_SEL_B"}, {0x45100, "WM_PIPE_A"}, {0x45104, "WM_PIPE_B"}, {0x45108, "WM_LP1"}, {0x4510C, "WM_LP2"}, {0x45110, "WM_LP3"}, {0x45120, "WM_LP1_SPR"},
	{0x45270, "WM_LINETIME_A"}, {0x45274, "WM_LINETIME_B"}, {0x48250, "BLC_PWM_CPU_CTL2"}, {0x48254, "BLC_PWM_CPU_CTL"}, {0x6001C, "PIPESRC_A"}, {0x64000, "DDI_BUF_CTL_A"},
	{0x64010, "DP_AUX_CTL_A"}, {0x64040, "DP_TP_CTL_A"}, {0x64100, "DDI_BUF_CTL_B"}, {0x64140, "DP_TP_CTL_B"}, {0x68070, "PF_POS_A"}, {0x68074, "PF_SIZE_A"}, {0x68080, "PF_CTL_A"},
	{0x68870, "PF_POS_B"}, {0x68874, "PF_SIZE_B"}, {0x68880, "PF_CTL_B"}, {0x6F000, "HTOTAL"}, {0x6F004, "HBLANK"}, {0x6F008, "HSYNC"}, {0x6F00C, "VTOTAL"}, {0x6F010, "VBLANK"},
	{0x6F014, "VSYNC"}, {0x6F030, "DATA_M"}, {0x6F034, "DATA_N"}, {0x6F040, "LINK_M"}, {0x6F044, "LINK_N"}, {0x6F400, "DDI_FUNC_CTL_EDP"}, {0x6F410, "MSA_MISC"}, {0x70030, "PIPE_MISC_A"},
	{0x71030, "PIPE_MISC_B"}, {0x70080, "CURACNTR"}, {0x70084, "CURABASE"}, {0x70088, "CURAPOS"}, {0x70180, "PLANE_CTL"}, {0x70184, "PLANE_LINOFF"}, {0x70188, "PLANE_STRIDE"},
	{0x7019C, "PLANE_SURF"}, {0x701A4, "PLANE_OFFSET"}, {0x7F008, "TRANSCONF_EDP"}, {0x100000, "FENCE0_LO"}, {0x100004, "FENCE0_HI"}, {0x101008, "GFX_FLSH_CNTL"}, {0x130040, "LCPLL_CTL"},
	{0xC2000, "SOUTH_CHICKEN1"}, {0xC2004, "SOUTH_CHICKEN2 (the light's step)"}, {0xC2020, "SOUTH_DSPCLK_GATE_D"}, {0xC4004, "SDEIMR"}, {0xC4008, "SDEIIR"}, {0xC400C, "SDEIER"}, {0xC4030, "SHOTPLUG_CTL"}, {0xC7204, "PP_CONTROL"},
	{0xC7208, "PP_ON_DELAYS"}, {0xC720C, "PP_OFF_DELAYS"}, {0xC7210, "PP_DIVISOR"}, {0xC8250, "BLC_PWM_PCH_CTL1"}, {0xC8254, "BLC_PWM_PCH_CTL2"}, {0x4A480, "GAMMA_MODE"}, {0x43208, "FBC_CTL"},
};
static std::string name(uint32_t a)
{
	for (auto &n : NAMES) if (n.reg == a) return n.name;
	char b[32];
	if (a >= 0x64E00 && a < 0x64F80) snprintf(b, sizeof b, "BUF_TRANS_%c[%u]", 'A' + (int)((a - 0x64E00) / 0x60), (a - 0x64E00) % 0x60 / 4);
	else if (a >= 0x4A000 && a < 0x4A400) snprintf(b, sizeof b, "PALETTE_A[%u]", (a - 0x4A000) / 4);
	else snprintf(b, sizeof b, "?");
	return b;
}
static bool isAux(uint32_t a) { return (a >= 0x64010 && a < 0x64028) || (a >= 0xE4110 && a < 0xE4328 && (a & 0xff) >= 0x10 && (a & 0xff) < 0x28); }
static double ms() { return (double)(chip.now - t0) / 1000; }

static void gttSaid()
{
	if (gtt[0]) printf("%9.2f  GTT          %u words from entry %u on\n", ms(), (unsigned)gtt[0], (unsigned)((gtt[1] - 0x800000) / 8));
	gtt[0] = 0;
}
static int silent;
uint32_t dryRd(uint32_t a) { if (a >= 0x800000) return chip.gone ? ~0u : chip.get(a); return chip.read(a); }
void dryWr(uint32_t a, uint32_t v)
{
	if (a >= 0x800000) { if (!gtt[0]++) gtt[1] = a; chip.r[a] = v; return; }
	gttSaid();
	const uint32_t was = a == 0xC7204 ? chip.get(a) : chip.get(a);
	if (a == 0x64010 && v >> 31) {
		const uint32_t w = chip.get(0x64014), len = (w & 0xff) + 1;
		const bool early = slowAux && chip.now < chip.powerAt + slowAux;
		const bool deaf = chip.deaf;
		if (early) chip.deaf = true;
		chip.write(a, v);
		chip.deaf = deaf;
		const bool lost = chip.get(a) >> 28 & 1;
		if (!lost || !silent++) {
			printf("%9.2f  AUX %s %05x %u bytes%s", ms(), w >> 28 == 8 ? "write" : w >> 28 == 9 ? "read " : "i2c  ", w >> 8 & 0xfffff, len, lost ? ": no answer" : "");
			if (w >> 28 == 8) printf(" = %02x", chip.dpcd[w >> 8 & 0xfffff]);
			puts("");
		}
		if (!lost) silent = 0;
		return;
	}
	const auto r = real.find(a);
	chip.write(a, v);
	if (isAux(a)) return;
	const char *mark = r == real.end() ? "not recorded" : r->second == v ? "as recorded" : "DIFFERS";
	if (r != real.end() && r->second != v) differ.insert(a);
	printf("%9.2f  %-20s %06x  %08x -> %08x  %s", ms(), name(a).c_str(), a, was, v, mark);
	if (r != real.end() && r->second != v) printf(" (%08x)", r->second);
	puts("");
}
void dryDelay(uint64_t us) { chip.now += us; chip.time(); }
uint64_t dryNow() { return chip.now * 1000; }

static void load(const char *file, bool look)
{
	FILE *f = fopen(file, "r");
	if (!f) { printf("can't open %s\n", file); exit(2); }
	char line[512];
	int table = -1;
	while (fgets(line, sizeof line, f)) {
		uint32_t a, v, w;
		if (look && strstr(line, "buffer table of port A:")) { table = 0; continue; }
		if (table >= 0 && table < 20) {
			char *p = line;
			for (int k = 0; k < 4 && table < 20; k++) real[0x64E00 + 4 * (uint32_t)table++] = (uint32_t)strtoul(p, &p, 16);
			continue;
		}
		const char *eq = strstr(line, " = ");
		if (eq && eq - line >= 6 && sscanf(eq + 3, "%8x", &v) == 1) {
			const char *p = eq;
			while (p > line && p[-1] != ' ') p--;
			if (sscanf(p, "%x", &a) == 1 && a >= 0x40000 && eq - p >= 5 && !(a & 3)) real[a] = v;
		}
		if (sscanf(line, "fence %u %8x %8x", &a, &v, &w) == 3) { real[0x100004 + 8 * a] = v; real[0x100000 + 8 * a] = w; }
	}
	fclose(f);
}
void dryLoad(const char *look, const char *fence, uint32_t slow)
{
	laptop(&chip);
	load(look, true);
	load(fence, false);
	chip.r.clear();
	for (auto &e : real) if (e.first != 0xC7200) chip.r[e.first] = e.second;
	chip.r[0xC6204] = 24;
	for (uint32_t i = 0; i < 2048; i++) chip.r[0x800000 + i * 8] = 0x8C001001 + i * 4096;
	chip.seen = t0 = chip.now;
	slowAux = slow;
	printf("%zu registers of the machine\n", real.size());
	if (!chip.good()) puts("the simulated chip says: NO PICTURE with the recorded values");
}
void dryPhase(const char *what) { gttSaid(); printf("\n== %s\n", what); t0 = chip.now; }
void drySleep() { gttSaid(); auto keep = chip.r; chip.sleepLosesAll(); chip.now += 5000000; (void)keep; }
void dryPlug(int port, bool dp) { uint8_t e[128]; monitorSays(e); chip.plug(port, dp, e); }
void dryUnplug(int port) { chip.plug(port, false, nullptr); }
void dryState()
{
	gttSaid();
	printf("           picture %s, light %s, broken rule: %s, %s; foul registers %d (%05x)\n", chip.picture() ? "there" : "NONE", chip.lit() ? "on" : "OFF", chip.broke ? chip.broke : "none",
	       chip.wrong.empty() ? "no warning" : chip.wrong.c_str(), chip.foul, chip.foulAt);
	std::string s;
	for (auto &e : real) {
		if (e.first == 0xC7200 || isAux(e.first) || chip.get(e.first) == e.second || (e.first >= 0x44400 && e.first < 0x44450)) continue;
		char b[80];
		snprintf(b, sizeof b, "\n             %-20s %06x is %08x, was %08x", name(e.first).c_str(), e.first, chip.get(e.first), e.second);
		s += b;
	}
	printf("           against the machine's own state:%s\n", s.empty() ? " the same" : s.c_str());
}
uint8_t *dryDpcd() { static uint8_t b; return &b; }
