// SPDX-License-Identifier: MIT
// idisp on a made-up Broadwell (HD 6000): a monitor on port B or C beside the laptop's own panel. The chip is the strict one of
// idisp_bdw_test.cpp, plus the display power well with everything that hangs on it, the ports' AUX and DDC and pipes B and C.
// Whatever happens to the monitor, the panel's registers and picture stay. Simulated: says nothing about a real monitor.
//   c++ -std=gnu++17 idisp_bdw_two_test.cpp idisp.cpp idisp_edid.cpp idisp_gen9.cpp idisp_panel.cpp
#define main onePanel
#include "idisp_bdw_test.cpp"
#undef main
#include <string>

namespace {
const uint32_t kOn = 1u << 31;

struct Two : Chip {
	uint8_t edid[3][128] = {}, dpc[3][0x700] = {};        // by socket, 1 and 2; edid[s][1] = 0: none there
	bool dp[3] = {}, runs[3] = {}, noWell = false, deafAux = false, noSensor = false, neverStops = false, noTrain = false;
	int port[3] = {-1, -1, -1}, stops = 0;
	double frames[3] = {};
	uint64_t seen = 0, pullAt = 0;
	uint32_t at = 0, guard = 0;            // guard 1: the panel's registers are nobody's; 2: the monitor's
	int reads = 0, goneRead = 0, oddRead = 0, oddKind = 0;
	std::string wrong;
	void say(const char *what, uint32_t a, uint32_t v) { if (!wrong.empty()) return; char b[160]; snprintf(b, sizeof b, "%s (%05x = %08x)", what, a, v); wrong = b; }
	bool well() { return get(0x45404) >> 30 & 1; }
	bool pll(uint32_t n) { return get(n ? 0x46060 : 0x46040) & kOn; }
	uint32_t sel(int s) { return get(0x46100 + 4 * (uint32_t)s) >> 29; }
	bool pclk(int s) { return s > 0 && (sel(s) < 3 || ((sel(s) == 4 || sel(s) == 5) && pll(sel(s) - 4))); }
	bool shows(int p) { const uint32_t o = (uint32_t)p * 0x1000; return well() && runs[p] && pclk(port[p]) && get(0x64000 + 0x100 * (uint32_t)port[p]) & kOn && get(0x60400 + o) & kOn && get(0x70180 + o) & kOn; }
	bool lp() { return (get(0x45108) | get(0x4510C) | get(0x45110)) & kOn; }
	void time()
	{
		const uint64_t d = now - seen;
		seen = now;
		if (gone) return;
		int n = get(0x7F008) >> 31;
		for (int p = 1; p < 3; p++) {
			if (runs[p] && (!well() || !pclk(port[p]))) { say("a pipe runs without its clock or power", (uint32_t)p, 0); runs[p] = false; stops++; }
			if (runs[p] && !(get(0x70008 + 0x1000 * (uint32_t)p) & kOn) && !neverStops) { runs[p] = false; stops++; }
			if (runs[p]) { frames[p] += (double)d / 16667; n++; }
		}
		if (n > 1 && lp()) say("low power watermarks with two pipes", 0x45108, get(0x45108));
	}
	// which registers hang on the well: transcoders A to C, pipes B and C with their interrupts, and the buffers of ports B to D
	bool onWell(uint32_t a)
	{
		return (a >= 0x60000 && a < 0x60500 && a != 0x6001C) || (a >= 0x61000 && a < 0x63000) || a == 0x70008 || (a >= 0x71000 && a < 0x73000) || (a >= 0x68800 && a < 0x69800) ||
		       (a >= 0x64100 && a < 0x64400) || (a >= 0x64E60 && a < 0x64F80) || (a >= 0x44410 && a < 0x44430);
	}
	bool panels(uint32_t a)
	{
		return (a >= 0x6F000 && a < 0x70000) || a == 0x7F008 || a == 0x6001C || (a >= 0x70080 && a < 0x70300) || (a >= 0x64000 && a < 0x64100) || (a >= 0x64E00 && a < 0x64E60) || a == 0x46100 ||
		       (a >= 0xC7200 && a < 0xC7214) || a == 0xC8250 || a == 0xC8254 || a == 0x48250 || a == 0x48254 || a == 0x45270 || (a >= 0x68000 && a < 0x68100) || (a >= 0x100000 && a < 0x100100) || a == 0x130040;
	}
	bool monitors(uint32_t a)
	{
		for (int p = 1; p < 3; p++) {
			const uint32_t o = (uint32_t)p * 0x1000, s = (uint32_t)port[p] * 0x100;
			if (runs[p] && ((a >= 0x60000 + o && a < 0x60500 + o) || (a >= 0x70000 + o && a < 0x70300 + o) || (a >= 0x64000 + s && a < 0x64100 + s) || a == 0x46100 + 4 * (uint32_t)port[p] || a == 0x46140 + 4 * (uint32_t)p)) return true;
		}
		return a == 0x45404;
	}
	void plug(int s, bool isDP, const uint8_t *e)
	{
		memset(edid[s], 0, 128);
		if (e) memcpy(edid[s], e, 128);
		dp[s] = isDP;
		memset(dpc[s], 0, sizeof dpc[s]);
		dpc[s][0] = 0x12; dpc[s][1] = 20; dpc[s][2] = 0x84;
	}
	void monitorAux(int s)
	{
		const uint32_t c = 0xE4010 + 0x100 * (uint32_t)s;
		uint8_t b[20], out[20] = {};
		for (int i = 0; i < 20; i++) b[i] = (uint8_t)(get(c + 4 + ((uint32_t)i & ~3u)) >> (24 - 8 * (i & 3)));
		now += 300;
		if (deafAux || !dp[s] || !edid[s][1]) { r[c] = (get(c) & ~kOn) | 1u << 28; return; }
		const uint32_t cmd = b[0] >> 4, ad = (b[0] & 15u) << 16 | (uint32_t)b[1] << 8 | b[2], len = b[3] + 1u;
		uint32_t n = 1;
		uint8_t *m = dpc[s];
		if (cmd == 8) for (uint32_t i = 0; i < len; i++) m[ad + i] = b[4 + i];
		if (cmd == 4) at = b[4];
		if ((cmd == 5 || cmd == 1) && ad == 0x50) { for (uint32_t i = 0; i < len; i++) out[1 + i] = edid[s][at++ % 128]; n = 1 + len; }
		if (cmd == 9) {
			static const uint32_t want[3] = {20, 10, 6};
			const bool ok = !noTrain && pclk(s) && get(0x64000 + 0x100 * (uint32_t)s) & kOn && sel(s) < 3 && m[0x100] == want[sel(s)];
			m[0x202] = m[0x203] = ok ? 0x77 : 0;
			m[0x204] = ok;
			for (uint32_t i = 0; i < len; i++) out[1 + i] = m[ad + i];
			n = 1 + len;
		}
		for (uint32_t i = 0; i < 20; i += 4) r[c + 4 + i] = (uint32_t)out[i] << 24 | (uint32_t)out[i + 1] << 16 | (uint32_t)out[i + 2] << 8 | out[i + 3];
		r[c] = (get(c) & ~(kOn | 0x1fu << 20)) | 1u << 30 | n << 20;
	}
	uint8_t *ddc()                         // pins 5 and 4 are ports B and C
	{
		const uint32_t pin = get(0xC5100) % 7;
		const int k = pin == 5 ? 1 : pin == 4 ? 2 : 0;
		return k && edid[k][1] && !dp[k] && (get(0xC5104) >> 1 & 0x7f) == 0x50 ? edid[k] : nullptr;
	}
	uint32_t read(uint32_t a)
	{
		now++;
		time();
		if (goneRead && ++reads >= goneRead) gone = true;
		if (gone) return ~0u;
		if (!well() && onWell(a)) say("read without the power well", a, 0);
		uint32_t v = Chip::rd(a);
		if (a == 0xC4000) { v = 0; for (int s = 1; s < 3; s++) if (!noSensor && edid[s][1] && get(0xC4030) & 0x10u << (8 * (s - 1)) && get(0xC2020) >> 12 & 1) v |= 1u << (20 + s); }
		if (a == 0xC5108) v = ddc() ? 1u << 11 : 1u << 10;
		if (a == 0xC510C && ddc()) { memcpy(&v, ddc() + at % 128, 4); at += 4; }
		if (a == 0x45404) v = (v & ~(1u << 30)) | (well() ? 1u << 30 : 0);
		for (uint32_t p = 1; p < 3; p++) {
			if (a == 0x70008 + p * 0x1000) v = (v & ~(1u << 30)) | (runs[p] ? 1u << 30 : 0);
			if (a == 0x70040 + p * 0x1000) v = (uint32_t)frames[p];
			if (a == 0x70048 + p * 0x1000) v = (uint32_t)frames[p] * 16667;
			if (a == 0x64000 + p * 0x100) v = (v & ~128u) | (v & kOn ? 0 : 128);
			if (a == 0x64044 + p * 0x100) v = (get(a - 4) >> 8 & 7) == 2 ? 1u << 25 : 0;
		}
		if (oddRead && !--oddRead) return oddKind == 0 ? ~0u : oddKind == 1 ? 0 : oddKind == 2 ? v ^ kOn : v ^ 0x00010101;
		return v;
	}
	void write(uint32_t a, uint32_t v)
	{
		now++;
		time();
		if (gone) return;
		const uint32_t was = get(a);
		if (!well() && onWell(a)) say("write without the power well", a, v);
		if (guard & 1 && panels(a) && v != was && !(a == 0xC7204 && (v & 0xf) == (was & 0xf))) say("the panel's register", a, v);
		if (guard & 2 && monitors(a) && (v ^ was) & (a == 0x45404 ? kOn : ~0u)) say("the monitor's register", a, v);
		for (int s = 1; s < 3; s++) if (a == 0x46100 + 4 * (uint32_t)s && v != was && get(0x64000 + 0x100 * (uint32_t)s) & kOn) say("a port's clock changed while it is on", a, v);
		if (a == 0x45404) {
			const bool on = (v & kOn && !noWell) || get(0x45400) >> 31, had = well();
			if (!on && (runs[1] || runs[2])) say("the well goes under a running pipe", a, v);
			writes++;
			r[a] = (v & ~(1u << 30)) | (on ? 1u << 30 : 0);
			if (on != had) for (auto &i : r) if (onWell(i.first)) i.second = 0;
			if (on != had) for (uint32_t m : {0x44414u, 0x44424u}) { r[m] = 0; r[m + 8] = 0x31; }       // the worst: every mask open
			return;
		}
		Chip::wr(a, v);
		if (gone) return;
		if (a == 0xC5104) at = 0;
		for (uint32_t p = 1; p < 3; p++) {
			if (a == 0x46140 + 4 * p && v) port[p] = (int)(v >> 29) - 1;
			if (a == 0x70008 + 0x1000 * p && get(a) & kOn && !(was & kOn)) {
				if (!pclk(port[p])) say("a pipe on without a clock", a, v);
				if (get(0x70180 + 0x1000 * p) & kOn) say("a pipe on with its plane", a, v);
				runs[p] = true;
			}
			if (a == 0xE4010 + 0x100 * p) { r[a] = v & ~(1u << 30 | 1u << 28 | 1u << 25); if (v & kOn) monitorAux((int)p); }
		}
	}
	void sleepLosesAll()
	{
		sleepLoses();
		runs[1] = runs[2] = false;
		for (auto &d : dpc) memset(d + 0x100, 0, 0x200);
	}
};

uint32_t trd(void *c, uint32_t a) { return ((Two *)c)->read(a); }
void twr(void *c, uint32_t a, uint32_t v) { ((Two *)c)->write(a, v); }
void tdelay(void *c, uint32_t us) { ((Two *)c)->now += us; ((Two *)c)->time(); }

// 1920x1080 at 60 Hz in the EDID
void monitorSays(uint8_t *b, uint32_t kHz = 148500)
{
	static const uint8_t head[25] = {0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00, 0x10, 0xac, 0x06, 0xf0, 1, 0, 0, 0, 0x07, 0x12, 0x01, 0x04, 0xa5, 0x29, 0x1a, 0x78, 0xee};
	memset(b, 0, 128);
	memcpy(b, head, sizeof head);
	for (int i = 38; i < 54; i++) b[i] = 1;
	static const uint8_t t[18] = {0, 0, 0x80, 0x18, 0x71, 0x38, 0x2d, 0x40, 0x58, 0x2c, 0x45, 0, 0, 0, 0, 0, 0, 0x1e};
	memcpy(b + 54, t, 18);
	b[54] = (uint8_t)(kHz / 10); b[55] = (uint8_t)(kHz / 10 >> 8);
	for (int k = 72; k < 126; k += 18) b[k + 3] = 0x10;
	uint8_t s = 0;
	for (int i = 0; i < 127; i++) s = (uint8_t)(s + b[i]);
	b[127] = (uint8_t)-s;
}

FBMode hd(uint32_t kHz = 148500, uint32_t w = 1920, uint32_t h = 1080)
{
	FBMode m = {};
	m.hActive = m.srcW = (uint16_t)w; m.vActive = m.srcH = (uint16_t)h;
	m.hBlank = 160; m.hSyncOff = 48; m.hSyncW = 32; m.vBlank = 62; m.vSyncOff = 3; m.vSyncW = 5;
	m.pclkKHz = kHz;
	return m;
}

struct Pair {
	Two c;
	IDisp panel, more;
	Pair(const Pair &) = delete;
	explicit Pair(bool wellByFirmware = true)
	{
		laptop(&c);
		c.r[0xC6204] = 24;                     // ASSUMED: 24 MHz, not in the real machine's register list; with 0 there no DisplayPort monitor is asked
		if (!wellByFirmware) { c.r[0x45400] = c.r[0x45404] = 0; for (uint32_t t : {0x60400u, 0x61400u, 0x62400u}) c.r[t] = 0; }
		panel = IDisp{};
		panel.io = IDIO{&c, trd, twr, tdelay, quiet};
		panel.gen = kIDHaswell;
		panel.bdw = true;
		c.seen = c.now;
		CHECK(idProbe(&panel) && !c.writes, "no panel, or %d writes", c.writes);
		c.guard = 1;
		CHECK(!idJoin(&more, &panel), "joined a panel that can't be switched");
		CHECK(idPanelArm(&panel) && !c.writes && idJoin(&more, &panel), "not joined");
		CHECK(more.pipe == 1 && more.trans == 1 && more.num == 1 && !more.on && more.cold && idCanSetModes(&more) && !idCanSetModes(&panel), "pipe %d", more.pipe);
	}
	void kept(const char *what) { CHECK(!c.broke && !c.foul && c.wrong.empty(), "%s: %s, %s, touched %05x", what, c.broke ? c.broke : "-", c.wrong.c_str(), c.foul ? c.foulAt : 0); }
	void plug(int s, bool isDP, uint32_t kHz = 148500) { uint8_t e[128]; monitorSays(e, kHz); c.plug(s, isDP, e); }
	bool find()
	{
		IDisp now = more;                              // as the kext does it, on a copy
		if (!idFindMonitor(&now, idPlugged(&more))) return false;
		idTake(&more, &now);
		return true;
	}
	bool mode(const FBMode &m)
	{
		IDState s;
		return idCompute(&more, m, IDSurface{0x8000000, (uint32_t)m.srcW * 4}, &s) && idSetMode(&more, &s);
	}
	bool alive() { const double f = c.frames[1]; tdelay(&c, 100000); return more.on && c.shows(1) && c.frames[1] > f + 4; }
	bool power(bool monitor, bool on)
	{
		c.guard = monitor ? 1 : c.runs[1] ? 2 : 0;
		const bool r = idSetPower(monitor ? &more : &panel, on);
		c.guard = 1;
		return r;
	}
	void light(int s, bool isDP) { plug(s, isDP); CHECK(find() && mode(hd()) && alive() && c.good(), "no picture on port %d: %s, on %d good %d", s, c.wrong.c_str(), more.on, c.good()); kept("on"); }
};

void plugs()
{
	for (int well = 0; well < 2; well++) for (int s = 1; s < 3; s++) for (int isDP = 0; isDP < 2; isDP++) {
		Pair p(well);
		CHECK(!idPlugged(&p.more) && !p.find() && !p.more.on, "a monitor from nowhere");
		p.light(s, isDP);
		CHECK(p.more.ddi == s && (p.more.link == kIDDP) == (bool)isDP && p.more.sink.edidLen == 128, "port %d link %d", p.more.ddi, p.more.link);
		CHECK((p.c.sel(s) < 3) == (bool)isDP && !(p.c.get(0x71030) & 1), "clock %u", p.c.sel(s));
		for (uint32_t k : {119000u, isDP ? 241500u : 162000u, 148500u}) CHECK(p.mode(hd(k)) && p.alive() && p.c.good(), "%u kHz", k);
		for (int i = 0; i < 3; i++) {
			CHECK(p.power(true, false) && !p.more.on && !p.c.runs[1] && p.c.good(), "monitor off");
			CHECK(p.power(true, true) && p.alive() && p.c.good(), "monitor on");
			CHECK(p.power(false, false) && !p.panel.on && !p.c.power && p.alive(), "panel off beside it");
			CHECK(p.power(false, true) && p.c.good() && p.alive(), "panel on beside it");
			CHECK(p.power(false, false) && p.power(true, false) && !p.c.runs[1], "both off");
			CHECK(p.power(true, true) && p.alive() && !p.panel.on, "the monitor alone, first");
			CHECK(p.power(false, true) && p.c.good() && p.alive(), "both on");
			p.kept("switching");
		}
		// pulled, and another put into the other socket
		p.c.plug(s, isDP, nullptr);
		CHECK(!idPlugged(&p.more), "still plugged");
		CHECK(p.power(true, false) && !p.c.runs[1] && p.c.good(), "a pulled one stays on");
		idDrop(&p.more);
		p.light(3 - s, !isDP);
		p.kept("moved");
	}
}

void badMonitors()
{
	for (int how = 0; how < 6; how++) {
		Pair p;
		p.plug(1, how != 5);
		if (how == 0) p.c.edid[1][127] ^= 1;                   // its sum is wrong
		if (how == 1) { memset(p.c.edid[1], 0, 128); p.c.edid[1][1] = 1; }
		if (how == 2) memset(p.c.edid[1], 0xff, 128);
		if (how == 3) p.c.deafAux = true;
		if (how == 4) p.c.dpc[1][1] = p.c.dpc[1][2] = 0;       // no lanes, no rate
		if (how == 5) p.c.edid[1][0] = 0x55;
		const uint64_t t = p.c.now;
		if (p.find()) p.mode(hd());
		CHECK(p.c.now - t < 3000000, "bad monitor %d costs %llu us", how, (unsigned long long)(p.c.now - t));
		CHECK(p.c.good() && (!p.more.on || p.c.shows(1)), "bad monitor %d", how);
		p.kept("bad monitor");
		p.c.deafAux = false;
		idDrop(&p.more);
		if (p.more.on) CHECK(p.power(true, false), "off");
		p.light(1, true);                                      // the next one is fine
	}
	{                                                              // it doesn't take the link
		Pair p;
		p.plug(1, true);
		CHECK(p.find(), "not found");
		p.c.noTrain = true;
		const uint64_t t = p.c.now;
		p.mode(hd());
		CHECK(p.c.now - t < 3000000 && p.c.good(), "%llu us", (unsigned long long)(p.c.now - t));
		p.kept("no link");
		p.c.noTrain = false;
		CHECK(p.mode(hd()) && p.alive(), "not after that either");
	}
	{                                                              // more than the chip or the link can do
		Pair p;
		p.plug(1, true);
		CHECK(p.find() && !p.mode(hd(650000)) && !p.mode(hd(148500, 4200, 1080)) && !p.c.runs[1], "took what can't be");
		p.c.dpc[1][1] = 6; p.c.dpc[1][2] = 0x81;               // one lane of 1.62 GHz
		CHECK(p.find() && !p.mode(hd()) && p.mode(hd(40000, 800, 600)) && p.alive(), "one slow lane");
		p.kept("limits");
	}
}

void sensorsAndWell()
{
	{                                                              // a sensor that never says anything: nobody is asked
		Pair p;
		p.plug(1, true);
		p.c.noSensor = true;
		const uint64_t t = p.c.now;
		CHECK(!idPlugged(&p.more) && !p.find() && p.c.now - t < 100000 && p.c.good(), "%llu us", (unsigned long long)(p.c.now - t));
		p.c.noSensor = false;
		CHECK(p.find() && p.mode(hd()) && p.alive(), "not later either");
		p.kept("sensor");
	}
	Pair p(false);                                                 // the well doesn't come on
	p.c.noWell = true;
	p.plug(2, true);
	const uint64_t t = p.c.now;
	CHECK(!p.find() && !p.more.on && p.c.now - t < 1000000 && p.c.good(), "%llu us", (unsigned long long)(p.c.now - t));
	p.kept("no well");
	p.c.noWell = false;
	CHECK(p.find() && p.mode(hd()) && p.alive(), "not later either");
	p.kept("well");
	Pair q(false);                                                     // found, then the well doesn't come on for the mode: its registers stay unread
	q.plug(1, true);
	CHECK(q.find(), "no monitor");
	q.c.r[0x45404] = 0;
	q.c.noWell = true;
	CHECK(!q.mode(hd()) && !q.more.on && q.c.good(), "the mode without the well");
	q.c.noWell = false;
	CHECK(q.mode(hd()) && q.alive(), "nor with it");
	q.kept("well at the mode");
}

void sleeping()
{
	// the cable stays, goes or comes; the firmware switches the well on or not; the sleep comes with the monitor off or, not told, on
	for (int how = 0; how < 12; how++) {
		Pair p;
		p.light(1, true);
		const bool told = how & 1, well = how & 2;
		if (told) CHECK(p.power(true, false), "off");
		CHECK(p.power(false, false), "panel off");
		p.c.sleepLosesAll();
		if (well) { p.c.r[0x45400] = 3u << 30; p.c.r[0x45404] = 1u << 30; }
		const int cable = how / 4;                             // 0 as before, 1 pulled, 2 another one
		if (cable) p.c.plug(1, true, nullptr);
		if (cable == 2) p.plug(2, false);
		tdelay(&p.c, 500000);
		CHECK(idResume(&p.panel) && idResume(&p.more), "resume");
		CHECK(!p.c.runs[1] && (!p.more.on || !well), "%d: the monitor is taken for lit", how);
		CHECK(p.power(false, true) && p.c.good(), "the panel is dark after sleep %d", how);
		if (!cable) CHECK(p.power(true, true) && p.alive(), "the monitor is dark after sleep %d", how);
		else {
			const uint64_t t = p.c.now;
			p.power(true, true);
			CHECK(p.c.now - t < 3000000, "%llu us for a monitor that isn't there", (unsigned long long)(p.c.now - t));
			if (p.more.on) CHECK(p.power(true, false), "off");
			idDrop(&p.more);
			if (cable == 2) CHECK(p.find() && p.more.ddi == 2 && p.mode(hd()) && p.alive(), "the new one");
			else { idIrqEnable(&p.more, true, true); p.light(1, true); }
		}
		CHECK(p.c.good(), "the panel after all that");
		p.kept("sleep");
	}
}

// the cable goes, the chip goes, or one register says nonsense, at every point of finding and lighting one
void inTheMiddle()
{
	int all;
	{ Pair p; p.plug(1, true); p.c.goneRead = 1 << 30; CHECK(p.find() && p.mode(hd()) && idSetPower(&p.more, false), "the whole way"); all = p.c.reads; }
	CHECK(all > 200, "%d reads", all);
	for (int n = 1; n < all; n += n < 200 ? 1 : 7) {
		Pair p;
		p.plug(1, true);
		p.c.goneRead = n;
		const uint64_t t = p.c.now;
		if (p.find()) { p.mode(hd()); idSetPower(&p.more, false); }
		CHECK(p.c.now - t < 3000000, "gone at read %d: %llu us", n, (unsigned long long)(p.c.now - t));
	}
	for (int kind = 0; kind < 4; kind++) for (int n = 1; n < all; n += 3) {
		Pair p;
		p.plug(1, true);
		p.c.oddRead = n; p.c.oddKind = kind;
		const uint64_t t = p.c.now;
		if (p.find()) p.mode(hd());
		CHECK(p.c.now - t < 6000000, "nonsense %d at read %d: %llu us", kind, n, (unsigned long long)(p.c.now - t));
		p.c.oddRead = 0;
		CHECK(p.c.good(), "nonsense %d at read %d: the panel is dark", kind, n);
		for (int i = 0; i < 3 && !(p.more.on && p.c.shows(1)); i++) { idSetPower(&p.more, false); if (p.find()) p.mode(hd()); }
		CHECK(p.more.on && p.alive(), "nonsense %d at read %d: dark for good", kind, n);
	}
	// pulled at any time while it is being lit
	for (uint64_t us = 0; us < 60000; us += 1500) {
		Pair p;
		p.plug(1, true);
		CHECK(p.find(), "not found");
		p.c.deafAux = us == 0;
		struct Pull { static void delay(void *c, uint32_t d) { Two *t = (Two *)c; tdelay(c, d); if (t->now > t->pullAt) t->deafAux = true; } };
		p.c.pullAt = p.c.now + us;
		p.panel.io.delay = p.more.io.delay = Pull::delay;
		const uint64_t t = p.c.now;
		p.mode(hd());
		p.power(true, false);
		CHECK(p.c.now - t < 3000000 && !p.c.runs[1] && p.c.good(), "pulled after %llu us", (unsigned long long)us);
		p.kept("pulled");
	}
}

// each output's own events, and the masks of pipe B after the well came on
void events()
{
	Pair p(false);
	idIrqEnable(&p.panel, true, true);
	p.light(1, true);
	idIrqEnable(&p.more, true, true);
	p.c.event(1, 1);
	CHECK(p.c.irq() && idIrq(&p.panel, 1) & idEvVblank(1) && !p.c.irq(), "no vblank from pipe B");
	p.c.event(0, 1);
	CHECK(idIrq(&p.panel, 2) & kIDEvVblank, "no vblank from the panel");
	CHECK(!idIrqCheck(&p.panel), "something wrong");
	// a sleep: the masks behind the well come back as they like, and the monitor's are ours again as soon as it is lit
	CHECK(p.power(true, false) && p.power(false, false), "off");
	p.c.sleepLosesAll();
	CHECK(idResume(&p.panel) && idResume(&p.more) && p.power(false, true) && p.power(true, true) && p.alive(), "dark after the sleep");
	CHECK(p.c.get(0x44414) == ~(1u | 1u << 31) && p.c.get(0x4441C) == 1, "pipe B's events: %08x %08x", p.c.get(0x44414), p.c.get(0x4441C));
	CHECK(p.c.get(0x44424) == ~0u && !p.c.get(0x4442C), "pipe C's events: %08x %08x", p.c.get(0x44424), p.c.get(0x4442C));
	p.kept("events");
}
}

int main()
{
	plugs();
	badMonitors();
	sensorsAndWell();
	sleeping();
	inTheMiddle();
	events();
	puts("idisp broadwell, two: ok");
	(void)onePanel;
}
