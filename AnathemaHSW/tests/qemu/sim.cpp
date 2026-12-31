// tests/bdw_sim.h behind QEMU's hd6000-3d. SPDX-License-Identifier: MIT
#include "../bdw_sim.h"
#include "sim.h"
static_assert(BDW_RP_STATE_CAP == RP_STATE_CAP && BDW_FOUND_ENTRY == Sim::foundEntry);

static void tell(const char *why, uint64_t a) { fprintf(stderr, "hd6000-3d: VIOLATION %s %llx\n", why, (unsigned long long)a); }
void *bdwNew(uint64_t *gtt, uint32_t *(*ram)(void *, uint64_t), void *of)
{
	Sim *s = new Sim;
	s->gtt = gtt; s->ram = ram; s->ramOf = of; s->tell = tell;
	return s;
}
void bdwTable(void *c, uint64_t (*entry)(void *, uint32_t)) { ((Sim *)c)->gttOf = entry; }
bool bdwShader(void *c) { return ((Sim *)c)->runs; }
unsigned bdwActed(void *c) { return ((Sim *)c)->acted; }
static void account(Sim *s) { if (s->skip) s->account([](const char *l) { fprintf(stderr, "hd6000-3d: %s\n", l); }); }
void bdwEnd(void *c) { account((Sim *)c); delete (Sim *)c; }
// a reset of the whole device: as after power on. What it has seen so far stays counted
void bdwPower(void *c)
{
	Sim *s = (Sim *)c, n;
	account(s);
	n.gtt = s->gtt; n.ram = s->ram; n.ramOf = s->ramOf; n.tell = s->tell;
	n.roIgnored = s->roIgnored; n.skip = s->skip; n.fresh = s->fresh; std::memset(s->dirs, 0, sizeof s->dirs); s->skipped.clear(); s->computed.clear(); s->batches = s->written = 0; n.violations = s->violations; n.jobs = s->jobs; n.resets = s->resets; n.irqs = s->irqs; n.t = s->t;
	std::swap(s->reg, n.reg); std::swap(s->tlb, n.tlb);
	s->gpr = s->ctx = 0; s->busyUntil = 0; s->hung = s->irq = s->frozen = s->never = s->ones = s->hangs = false; s->units = 0xdead; s->l3 = 0;
}
uint32_t bdwRead(void *c, uint32_t r, uint64_t now) { Sim *s = (Sim *)c; if (now > s->t) s->t = now; return s->rd(r); }
void bdwWrite(void *c, uint32_t r, uint32_t v, uint64_t now) { Sim *s = (Sim *)c; if (now > s->t) s->t = now; s->wr(r, v); }
void bdwFault(void *c, const char *what)
{
	if (const char *more = strchr(what, '+')) { bdwFault(c, std::string(what, more - what).c_str()); bdwFault(c, more + 1); return; }      // skip+mute=1
	Sim *s = (Sim *)c; const std::string w = what;
	s->frozen = w == "frozen"; s->never = w == "never"; s->ones = w == "silent"; s->hangs = w == "hangs"; if (w == "hang") s->hung = true;
	if (w == "readonly") s->roIgnored = true;          // clients can write to read-only pages: the chip is like that, for good
	if (w == "skip") s->skip = true;                   // drawing and dispatches are passed over and counted: bdw_skip.h
	if (sscanf(what, "mute=%d", &s->mute) > 0) s->muteLate = false;       // so many batches get no answer at all, then it answers again
	if (sscanf(what, "mutelate=%d", &s->mute) > 0) s->muteLate = true;    // the same with all of their commands done
	if (w == "fresh") s->fresh = true;                                            // it always sees the newest directory entry
	s->wakeNever = w == "wakenever";                   // the engine's part of the chip never says that it is awake
	s->wakeUs = 20; sscanf(what, "wakelate=%u", &s->wakeUs);              // it says so after so many us
	s->forgets = w == "forgets";                       // its sleep loses the ring's registers
	s->oddIn = !strncmp(what, "odd=", 4) ? (uint32_t)atoi(what + 4) : 0;
}
void bdwSaid(void *c, char *to, size_t n)
{
	Sim *s = (Sim *)c;
	snprintf(to, n, "naps %u acted %u violations %d last '%s' clearings %d resets %d interrupts %d faults %d read-only %d old directory entries %d%s", s->naps, (unsigned)s->acted, s->violations, s->last, s->jobs, s->resets, s->irqs, s->faults, s->roWrites, s->staleDirs, s->hung ? " HUNG" : "");
}
