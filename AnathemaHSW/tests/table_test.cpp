// Can an engine meet an entry that isn't there? Each way a directory or a table changes, on the simulated chip, whose own check (sim.h, audit) ends the program if it can.
// c++ -std=gnu++17 -g table_test.cpp ../hgt.cpp ../hgt_eu.cpp ../hgt_parse.cpp -o t && ./t        SPDX-License-Identifier: MIT
#define HGT_TESTS
#include "sim.h"
#include <memory>
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __func__, __LINE__, #c); fails++; } } while (0)
static int allocsLeft = -1;                             // so many more succeed; -1: all
static bool (*realAlloc)(void *, uint32_t, HgtMem *);
static const uint32_t LAST = 0x7ffff000;                // the last page of a client

struct Rig {
	Sim s; HgtOps o; std::unique_ptr<Hgt> h{new Hgt()}; int rc;
	Rig() { o = s.ops(); realAlloc = o.alloc; HgtOps few = o; few.alloc = [](void *c, uint32_t n, HgtMem *m) { if (!allocsLeft) return false; allocsLeft -= allocsLeft > 0; return realAlloc(c, n, m); };
		rc = hgtStart(h.get(), &few, (uint64_t)BORDER << 12); h->unchecked = true; }
	~Rig() { hgtStop(h.get()); CHECK(!s.violations); CHECK(rc || s.audits > 2); CHECK(h->stuck || !s.allocs); }
	void run() { for (int i = 0; i < 2000000 && !hgtIdle(h.get()); i++) { hgtPump(h.get()); s.t += 1000000; } }
	HgtSpace *open() { int e; return hgtOpen(h.get(), &e); }
};
struct Buf {
	Rig &r; HgtMem m{}; HgtSpace *sp; uint32_t va, at = 0;
	Buf(Rig &r, HgtSpace *sp, uint32_t va, uint32_t pages = 1) : r(r), sp(sp), va(va) { r.o.alloc(r.o.ctx, pages, &m); CHECK(!hgtMap(r.h.get(), sp, va, m.bus, pages)); }
	~Buf() { if (!r.h->stuck) r.o.free(r.o.ctx, &m); }
	uint32_t *p() { return (uint32_t *)m.cpu; }
	void put(std::initializer_list<uint32_t> l) { for (uint32_t v : l) p()[at++] = v; }
	void store(uint32_t a, uint32_t v) { put({MI(OP_STORE_DW, 2), 0, a, v}); }
	int go() { put({MI(OP_BATCH_END, 0), 0}); HgtBatch b{va, at * 4}; at = 0; uint64_t q; return hgtSubmit(r.h.get(), sp, &b, 1, &q); }
	void spin() { put({MI(OP_BATCH_START, 0) | MI_BATCH_PPGTT, va}); }      // for ever
};
// A job that writes to what was never mapped: in a table that is there, where no table is, the first page and the last, around each table's edges; then reads it back into its own page
static void everywhere(Rig &r, HgtSpace *s)
{
	Buf c(r, s, 0x10000, 2), d(r, s, 0x400000);
	uint32_t n = 0; const uint32_t at[] = {0, 0x12000, 0x3ff000, 0x401000, 0x7ff000, 0x800000, 0x40000000, 0x7fbff000, 0x7fc00000, LAST, LAST + 0xffc};
	for (uint32_t a : at) { c.store(a, 0x5ec2e7); c.put({MI(OP_SRM, 1), 0x2608, a}); }
	c.store(0x400000, ++n + 77);
	CHECK(!c.go()); r.run(); CHECK(s->dead || d.p()[0] == 78);
	hgtQuiesce(r.h.get(), s); hgtUnmap(r.h.get(), s, 0x10000, 2); hgtUnmap(r.h.get(), s, 0x400000, 1);
}
static void maps()                                      // mapping and unmapping, also under a running job, and the last page
{
	Rig r; HgtSpace *a = r.open(), *b = r.open(); everywhere(r, a); everywhere(r, b); everywhere(r, a);
	{ Buf ca(r, a, 0x10000), l(r, a, LAST), edge(r, a, 0xbff000, 2); ca.store(LAST + 0xffc, 5); ca.store(0xbff000, 6); ca.store(0xc00000, 7); CHECK(!ca.go()); r.run(); CHECK(l.p()[1023] == 5 && edge.p()[0] == 6 && edge.p()[1024] == 7);
	  ca.spin(); CHECK(!ca.go()); for (int i = 0; i < 50; i++) hgtPump(r.h.get());
	  CHECK(r.s.inBatch); hgtUnmap(r.h.get(), a, LAST, 1); hgtUnmap(r.h.get(), a, 0xbff000, 2); r.s.audit("unmapped under a job");
	  Buf n(r, a, 0x20000000, 3); r.s.audit("mapped under a job"); r.run(); CHECK(a->dead && !b->dead); everywhere(r, b); hgtClose(r.h.get(), a); hgtClose(r.h.get(), b); }
}
static void memory()                                    // it runs out at each step of a mapping over 4 tables, of an opening and of a start
{
	for (int n = 0; n < 4; n++) { Rig r; HgtSpace *a = r.open(); everywhere(r, a); HgtMem m; r.o.alloc(r.o.ctx, 3073, &m);
		allocsLeft = n; CHECK(hgtMap(r.h.get(), a, 0x10000000, m.bus, 3073) == HGT_ENOMEM); allocsLeft = -1; r.s.audit("no memory"); everywhere(r, a);
		{ Buf c(r, a, 0x10000); for (uint32_t k = 0; k < 5; k++) c.store(0x10000000 + (k << 22), 1); CHECK(!c.go()); r.run(); }
		hgtClose(r.h.get(), a); r.o.free(r.o.ctx, &m); }
	for (int n = 0; n < 3; n++) { Rig r; HgtSpace *b = r.open(); allocsLeft = n; CHECK(!r.open()); allocsLeft = -1; everywhere(r, b); HgtSpace *a = r.open(); CHECK(a); everywhere(r, a); hgtClose(r.h.get(), a); hgtClose(r.h.get(), b); }
	bool came = false; for (int n = 0; n < 60 && !came; n++) { allocsLeft = n; Rig r; allocsLeft = -1; came = !r.rc; } CHECK(came);
}
static void places()                                    // every place taken, given back in the other order with work waiting, and taken again
{
	Rig r; std::vector<HgtSpace *> s; for (int turn = 0; turn < 2; turn++) { while (HgtSpace *x = r.open()) s.push_back(x); CHECK(s.size() > 3); for (size_t i = 0; i < s.size(); i += 9) everywhere(r, s[i]);
		while (!s.empty()) { HgtSpace *x = s.back(); { Buf c(r, x, 0x10000); if (s.size() % 2) { c.store(0x10800, 1); c.go(); } else if (s.size() == 6 && !turn) { c.spin(); c.go(); for (int i = 0; i < 20; i++) hgtPump(r.h.get()); } hgtClose(r.h.get(), x); } s.pop_back(); if (s.size() % 16 == 1) everywhere(r, s[0]); } }
}
static void sleeps()                                    // the global table is lost in it, as after S3
{
	Rig r; HgtSpace *a = r.open(); everywhere(r, a);
	for (int i = 0; i < 3; i++) { { Buf c(r, a, 0x10000); c.store(0x10800, 9); c.go(); hgtSleep(r.h.get()); for (uint32_t k = BORDER + HGT_GUARD; k < HGT_GGTT_END; k++) r.s.gtt[k] = 0; r.s.reg[PP_DIR_BASE] = 0; memset(r.s.pde, 0, sizeof r.s.pde);
		CHECK(!hgtWake(r.h.get())); r.run(); CHECK(c.p()[512] == 9); hgtQuiesce(r.h.get(), a); } everywhere(r, a); HgtSpace *b = r.open(); everywhere(r, b); hgtClose(r.h.get(), b); }
	hgtClose(r.h.get(), a);
}
static void resets(bool answered)                       // a job that never ends. Unanswered: the engine runs on, and its client goes meanwhile; then the driver
{
	Rig r; HgtSpace *a = r.open(), *b = r.open(); everywhere(r, a); everywhere(r, b);
	{ Buf c(r, a, 0x10000), d(r, a, 0x400000); r.s.resetWorks = answered; for (uint32_t k = 0; k < 8; k++) c.store(0x400000 + k * 0x400000, k); c.spin(); CHECK(!c.go()); r.run(); CHECK(a->dead && r.h->stuck == !answered);
	  auto on = [&] { if (answered) return; CHECK(r.s.mayRun()); r.s.tlb.clear(); r.s.loadDir(r.s.reg[PP_DIR_BASE]);          // "it is unknown when that update will take effect" (manual, volume 5, directory entries): now
		const int before = r.s.absent; for (uint32_t va : {0x10000u, 0x400000u, 0x2000000u, 0x7fc00000u, LAST}) *r.s.pp(va) = 1; CHECK(r.s.absent == before); };
	  if (answered) everywhere(r, b);
	  on(); CHECK(hgtClose(r.h.get(), a) == answered); on(); hgtClose(r.h.get(), b); on(); hgtStop(r.h.get()); on(); }
}
int main(int argc, char **argv)                         // [PART]
{
	void (*const part[])() = {maps, memory, places, sleeps, [] { resets(true); }, [] { resets(false); }};
	setvbuf(stdout, nullptr, _IOLBF, 0);
	for (int i = 0; i < 6; i++) if (argc < 2 || atoi(argv[1]) == i) part[i]();
	printf(fails ? "table_test: %d FAILED\n" : "table_test: ok\n", fails); return !!fails;
}
