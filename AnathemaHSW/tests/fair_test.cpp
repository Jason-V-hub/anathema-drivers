// Who pays for jobs that hang: how long the desktop stands, whose jobs are then stopped sooner, and for how long that is remembered (hgt.h, HGT_LOST_*)
//   fair_test [NAME]: one case. SPDX-License-Identifier: MIT
#define HGT_TESTS
#include "sim.h"
#include "copyjob.h"
#include <memory>
#include <string.h>
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __func__, __LINE__, #c); fails++; } } while (0)
typedef unsigned long long ull;
static const uint64_t MS = 1000000, SEC = 1000 * MS;
enum { ENDLESS = ~0u };

struct Pc {
	Sim s; HgtOps o; std::unique_ptr<Hgt> h{new Hgt()}; uint32_t pid = 1000; HgtSpace *ws; HgtMem wsMem{};
	Pc()
	{
		s.verbose = false; o = s.ops(); CHECK(!hgtStart(h.get(), &o, (uint64_t)BORDER << 12)); h->unchecked = false;
		int e; ws = hgtOpen(h.get(), &e, {88, 88, {88}}); CHECK(ws && o.alloc(o.ctx, 1, &wsMem) && !hgtMap(h.get(), ws, 0x30000, wsMem.bus, 1));
	}
	~Pc() { hgtClose(h.get(), ws); o.free(o.ctx, &wsMem); CHECK(!hgtLeftovers(h.get()) && !h->lost); for (const HgtAccount &a : h->account) CHECK(!a.refs); hgtStop(h.get()); CHECK(!s.allocs && !s.violations); }
	void step(uint64_t ns) { s.t += ns; hgtPump(h.get()); }
	void pass(uint64_t ns) { for (const uint64_t end = s.t + ns; s.t < end; ) step(10 * MS); }
	void picture(uint64_t *q) { uint32_t *p = (uint32_t *)wsMem.cpu, n = 0; for (uint32_t v : {MI(OP_STORE_DW, 2), 0u, 0x30800u, 1u, MI(OP_BATCH_END, 0), 0u}) p[n++] = v; HgtBatch b{0x30000, n * 4}; CHECK(!hgtSubmit(h.get(), ws, &b, 1, q)); }
};
// A start of program `code` of user uid: its connection and one job on the chip's threads
struct Start {
	Pc &m; HgtSpace *s; HgtMem c{}, k{}; uint64_t q = 0;
	Start(Pc &m, uint32_t uid, uint8_t code) : m(m)
	{
		int e; s = hgtOpen(m.h.get(), &e, {++m.pid, uid, {code}}); CHECK(s);
		CHECK(m.o.alloc(m.o.ctx, 1, &c) && m.o.alloc(m.o.ctx, 1, &k) && !hgtMap(m.h.get(), s, 0x10000, c.bus, 1) && !hgtMap(m.h.get(), s, 0x20000, k.bus, 1));
	}
	~Start() { hgtClose(m.h.get(), s); m.o.free(m.o.ctx, &c); m.o.free(m.o.ctx, &k); }
	void go(uint32_t ms)
	{
		uint32_t *p = (uint32_t *)c.cpu; spinPage((uint32_t *)k.cpu, ms == ENDLESS ? ENDLESS : ms * 1000);
		uint32_t *e = copyGroups(p, 0x20000, 0, 140); *e++ = MI(OP_BATCH_END, 0); *e++ = 0;
		HgtBatch b{0x10000, (uint32_t)(e - p) * 4}; CHECK(!hgtSubmit(m.h.get(), s, &b, 1, &q));
	}
	// Runs it to its end, with the desktop waiting from its first ms on, or not. True: it was finished. *stood: how long the desktop waited
	bool runs(uint32_t ms, bool waiting = true, uint64_t *stood = nullptr)
	{
		go(ms); while (m.h->cur != s) m.step(MS);      // a new program may be held back for a while
		m.step(MS);
		uint64_t w = 0; const uint64_t from = m.s.t; if (waiting) m.picture(&w);
		while (waiting && m.ws->completed < w) m.step(MS);
		if (stood) *stood = m.s.t - from;
		while (s->completed < q) m.step(MS);
		CHECK(!m.ws->dead && m.ws->good == m.ws->submitted);
		return !s->dead && s->good >= q;
	}
};
static uint64_t hangs(Pc &m, uint32_t uid, uint8_t code) { Start a(m, uid, code); uint64_t stood; CHECK(!a.runs(ENDLESS, true, &stood)); return stood; }

// One program that hangs the chip, is started again and hangs it again, ten times: the desktop stands so long
static void ten()
{
	Pc m; uint64_t first = 0, sum = 0, last = 0;
	printf("  the desktop stood, in ms:");
	for (int i = 0; i < 10; i++) { last = hangs(m, 501, 1); sum += last; if (!i) first = last; printf(" %llu", (ull)(last / MS)); }
	printf(", in all %llu\n", (ull)(sum / MS));
	CHECK(first <= 2500 * MS); CHECK(sum <= 8500 * MS);
}
// The user's other programs, and other users', are not to pay for it: a new one whose first job takes 600 ms, and one of 1.5 s
static void innocent()
{
	Pc m; for (int i = 0; i < 10; i++) hangs(m, 501, 1);
	for (uint32_t uid : {502u, 501u}) for (uint32_t ms : {600u, 1500u}) { Start b(m, uid, (uint8_t)(ms / 100)); const bool good = b.runs(ms); printf("  user %u, another program, a job of %u ms: %s\n", uid, ms, good ? "finished" : "STOPPED"); CHECK(good); }
	{ Start b(m, 502, 1); CHECK(b.runs(600)); }                  // the same program, of another user
	for (uint32_t c = 20; c < 250; c++) { Start b(m, 501, (uint8_t)c); CHECK(b.runs(1, false)); }
	{ Start a(m, 501, 1); CHECK(!a.runs(600)); }                 // nor is it forgotten for more that came and went than there are places
}
// One or two hangs are held against nobody, after ten a minute is enough, however often the program tries meanwhile
static void forgiven()
{
	{ Pc m; for (int i = 0; i < 2; i++) { hangs(m, 501, 1); Start a(m, 501, 1); const bool good = a.runs(600); printf("  after %d hangs a job of 600 ms of the same program: %s\n", i + 1, good ? "finished" : "STOPPED"); CHECK(good); } }
	for (uint32_t every : {5u, 2u}) {
		Pc m; for (int i = 0; i < 10; i++) hangs(m, 501, 1);
		const uint64_t from = m.s.t; bool good = false; uint32_t n = 0;
		while (!good && m.s.t - from < 300 * SEC) { m.pass(every * SEC); Start a(m, 501, 1); n++; good = a.runs(600); }
		printf("  after ten hangs a job of 600 ms every %u s: %s after %llu s, %u were stopped\n", every, good ? "the first one finished" : "NONE finished", (ull)((m.s.t - from) / SEC), good ? n - 1 : n);
		CHECK(good && m.s.t - from <= 65 * SEC);
	}
}
int main(int argc, char **argv)
{
	const struct { const char *name; void (*f)(); } all[] = {{"ten", ten}, {"innocent", innocent}, {"forgiven", forgiven}};
	for (auto &c : all) if (argc < 2 || !strcmp(argv[1], c.name)) { const int was = fails; printf("== %s\n", c.name); c.f(); printf("%s %s\n", fails == was ? "ok  " : "FAIL", c.name); }
	return fails != 0;
}
