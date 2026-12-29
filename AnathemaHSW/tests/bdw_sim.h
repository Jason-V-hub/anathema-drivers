// A Broadwell render engine for hgt's host tests: global table with 8-byte entries, ring, register images, and the three levels of a client's page tables, which it walks itself and
// remembers (tlb) until it is told to forget. What must not happen counts as a violation. Written against 3D-STATE's register facts, not against a real chip. SPDX-License-Identifier: MIT
#pragma once
#include "../hgt.h"
#include "../hgt_regs.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

enum : uint32_t { BORDER = 65536, GPR = 0x2600, OP_SPIN = 0x7e, OP_WORK = 0x7d, OP_LOOK = 0x7c, IMAGE_AT = 0x40 };       // OP_SPIN: never ends. OP_WORK: us in the next dword. OP_LOOK: GPR = what is at that address
struct Sim {
	std::map<uint32_t, uint32_t> reg;
	std::vector<uint64_t> gtt = std::vector<uint64_t>(HGT_GGTT_END, 0);
	std::map<uint64_t, uint32_t *> mem;             // bus page -> memory
	std::map<void *, uint64_t *> kept;              // what the driver has right now; what it keeps on purpose after a dead reset goes with the chip
	std::map<uint32_t, uint64_t> tlb;               // va page -> entry
	uint32_t gpr = 0, ctx = 0;
	uint64_t t = 0, busyUntil = 0, nextBus = 0xfff00000ull, nextDir = 0;
	int violations = 0, allocs = 0, live = 0, roWrites = 0, faults = 0, irqs = 0, resets = 0;
	bool hung = false, verbose = false, irq = false;
	// planted
	bool never = false, ones = false, loseIrq = false, gdrstStuck = false, frozen = false;
	int failAt = -1; uint32_t oddIn = 0; uint32_t oddReg = 0, oddValue = 0; int oddTimes = 0; uint64_t seed = 1;
	uint32_t writeCount = 0, loseWriteAt = 0;       // that one write to the global table gets lost
	const char *last = "";

	void bad(const char *why, uint64_t a = 0) { violations++; last = why; if (verbose) printf("  VIOLATION %s %llx\n", why, (unsigned long long)a); }
	uint32_t rnd() { seed = seed * 6364136223846793005ull + 1442695040888963407ull; return (uint32_t)(seed >> 33); }
	uint32_t *page(uint64_t bus) { auto i = mem.find(bus & PTE_ADDR); return i == mem.end() ? nullptr : i->second; }
	uint32_t *gg(uint32_t a)
	{
		const uint64_t e = a >> 12 < HGT_GGTT_END ? gtt[a >> 12] : 0;
		uint32_t *p = e & 1 ? page(e) : nullptr;
		if (!p) { bad("global address without memory", a); hung = true; static uint32_t none; return &none; }
		return p + (a >> 2 & 1023);
	}
	uint64_t pdp(uint32_t n) { return (uint64_t)reg[0x2274 + n * 8] << 32 | reg[0x2270 + n * 8]; }
	uint32_t *walk(uint64_t va, bool write)
	{
		if (va >> 32) { bad("address above 4 GB", va); return nullptr; }
		if (!(reg[GFX_MODE] & PPGTT_ENABLE)) { bad("client's address without its paging"); return nullptr; }
		const uint32_t v = (uint32_t)(va >> 12);
		auto i = tlb.find(v);
		if (i == tlb.end()) {
			const uint32_t *d = page(pdp(v >> 18));
			if (!d) { bad("directory isn't memory of ours", pdp(v >> 18)); hung = true; return nullptr; }
			const uint64_t pde = ((const uint64_t *)d)[v >> 9 & 511];
			const uint32_t *pt = pde & 1 ? page(pde) : nullptr;
			if (!pt) { faults++; hung = true; return nullptr; }
			i = tlb.emplace(v, ((const uint64_t *)pt)[v & 511]).first;
		}
		const uint64_t e = i->second;
		if (!(e & 1)) { faults++; hung = true; return nullptr; }
		uint32_t *p = page(e);
		if (!p) { bad("page was given back and is still used", va); hung = true; return nullptr; }
		if (write && !(e & 2)) { roWrites++; return nullptr; }
		return p + (va >> 2 & 1023);
	}
	void pte(uint32_t r, uint32_t v) { if (++writeCount == loseWriteAt) return; uint64_t &e = gtt[(r - GSM) / 8]; e = r & 4 ? (e & 0xffffffff) | (uint64_t)v << 32 : (e & ~0xffffffffull) | v; }

	static uint32_t len(uint32_t c)
	{
		const uint32_t op = c >> 23;
		if (c >> 29 == 3) return (c & 0xff) + 2;
		return op == OP_WORK || op == OP_LOOK ? 2 : op < 0x10 || op == OP_SPIN ? 1 : (c & 0xff) + 2;
	}
	// lengths that this generation has: the engine reads on in the middle of a command otherwise
	void size(uint32_t c, uint32_t n) { if (len(c) != n) { bad("command of a wrong length", c); hung = true; } }
	void masked(uint32_t r, uint32_t v) { reg[r] = (reg[r] & ~(v >> 16)) | (v & v >> 16 & 0xffff); }
	void image(uint32_t a, bool save)
	{
		uint32_t at = a + 4096 + IMAGE_AT;
		for (uint32_t i = 0; i < 9; i++, at += 8) {
			const uint32_t r = i == 8 ? GPR : 0x2270 + (i ^ 1) * 4;
			if (save) { *gg(at) = r; *gg(at + 4) = i == 8 ? gpr : reg[r]; }
			else if (*gg(at) != r) { bad("register image without its form", a); }
			else if (i == 8) gpr = *gg(at + 4); else reg[r] = *gg(at + 4);
		}
	}
	void lri(const uint32_t *c, bool priv) { for (uint32_t i = 1; i + 1 < len(c[0]); i += 2) if (c[i] == GPR) gpr = c[i + 1]; else if (!priv) continue; else if (c[i] >= 0x2270 && c[i] < 0x2290) reg[c[i]] = c[i + 1]; else masked(c[i], c[i + 1]); }
	void batch(uint32_t va)
	{
		for (uint32_t n = 0; !hung; n++) {
			uint32_t c[8] = {};
			const uint32_t *p = walk(va, false);
			if (!p || n > 400000) { hung = true; return; }
			c[0] = *p;
			for (uint32_t i = 1; i < len(c[0]) && i < 8; i++) { p = walk(va + i * 4, false); if (!p) return; c[i] = *p; }
			reg[RING_ACTHD] = va;
			switch (c[0] >> 23) {
			case OP_NOOP: break;
			case OP_BATCH_END: return;
			case OP_SPIN: hung = true; return;
			case OP_WORK: busyUntil = (busyUntil > t ? busyUntil : t) + c[1] * 1000ull; break;
			case OP_STORE_DW: if (c[0] & MI_GLOBAL_GTT) break; if (uint32_t *q = walk((uint64_t)c[2] << 32 | c[1], true)) *q = c[3]; break;
			case OP_SRM: if (c[0] & MI_GLOBAL_GTT) break; if (uint32_t *q = walk(c[2], true)) *q = c[1] == GPR ? gpr : reg[c[1]]; break;
			case OP_LRI: lri(c, false); break;
			case OP_LOOK: if (uint32_t *q = walk(c[1], false)) gpr = *q; break;
			default: bad("command that the test doesn't know", c[0]); hung = true;
			}
			va += len(c[0]) * 4;
		}
	}
	void run()
	{
		while (!hung && !frozen && t >= busyUntil && reg[RING_CTL] & 1 && !(reg[RING_MI_MODE] & STOP_RING) && reg[RING_HEAD] != reg[RING_TAIL]) {
			uint32_t c[8] = {}, h = reg[RING_HEAD], bytes = HGT_RING_PAGES * 4096;
			auto dw = [&](uint32_t i) { return *gg(reg[RING_START] + (h + i * 4) % bytes); };
			c[0] = dw(0);
			const uint32_t n = len(c[0]);
			for (uint32_t i = 1; i < n && i < 8; i++) c[i] = dw(i);
			reg[RING_IPEHR] = c[0];
			if (c[0] >> 27 == PIPE_CONTROL >> 27) {
				size(c[0], 6);
				if (c[1] & PC_TLB_INV) { if (!(c[1] & PC_CS_STALL)) bad("TLB invalidation without a stall"); tlb.clear(); }
				if (c[1] & PC_QW_WRITE) { if (!(c[1] & PC_GLOBAL_GTT)) bad("write of the ring into a client's space"); uint32_t *q = gg(c[2]); q[0] = c[4]; q[1] = c[5]; }
			} else switch (c[0] >> 23) {
			case OP_NOOP: case OP_ARB_ON_OFF: break;
			case OP_USER_INTERRUPT: irqs++; if (!(reg[RING_IMR] & 1) && !loseIrq) irq = true; break;
			case OP_STORE_DW: size(c[0], 4); *gg(c[1]) = c[3]; break;
			case OP_SRM: size(c[0], 4); *gg(c[2]) = c[1] == GPR ? gpr : reg[c[1]]; break;
			case OP_LRI: lri(c, true); break;
			case OP_SET_CONTEXT: {
				size(c[0], 2);
				if (ctx) image(ctx, true);
				ctx = c[1] & ~0xfffu;
				if (!(c[1] & MI_RESTORE_INHIBIT)) image(ctx, false); else for (uint32_t i = 0; i < 8; i++) reg[0x2270 + i * 4] = 0;       // forgotten
				break;
			}
			case OP_BATCH_START:
				size(c[0], 3);
				if (!(c[0] & MI_BATCH_PPGTT)) { bad("a privileged batch", c[1]); hung = true; break; }
				if (c[2]) bad("batch above 4 GB");
				batch(c[1]);
				break;
			default: bad("unknown command on the ring", c[0]); hung = true;
			}
			reg[RING_HEAD] = (h + n * 4) % bytes;
		}
	}
	void reset() { const uint32_t keep = reg[RESET_CTL]; for (uint32_t r : {RING_CTL, RING_HEAD, RING_TAIL, RING_START, GFX_MODE, RENDER_HWS_PGA}) reg[r] = 0; for (uint32_t i = 0; i < 8; i++) reg[0x2270 + i * 4] = 0;
		reg[RESET_CTL] = keep & ~3u; tlb.clear(); gpr = rnd(); ctx = 0; hung = false; busyUntil = 0; resets++; }
	bool awake(uint32_t r) { return r >= GT_DOMAIN_END || r == GDRST || r == FORCEWAKE_MT || reg[FORCEWAKE_ACK] & 1; }
	uint32_t rd(uint32_t r)
	{
		t += 50;
		if (ones) return ~0u;
		if (!awake(r)) bad("register of a sleeping engine", r);
		run();
		if (oddTimes && (!oddReg || oddReg == r)) { oddTimes--; return oddReg ? oddValue : rnd(); }
		if (oddIn && !(rnd() % oddIn)) return rnd() & 1 ? rnd() : rnd() & 1 ? 0 : ~0u;
		if (r >= GSM) { const uint64_t e = gtt[(r - GSM) / 8]; return r & 4 ? e >> 32 : (uint32_t)e; }
		if (r == RING_MI_MODE) return (reg[r] & ~MODE_IDLE) | (!hung && !frozen && t >= busyUntil && ((reg[r] & STOP_RING) || !(reg[RING_CTL] & 1) || reg[RING_HEAD] == reg[RING_TAIL]) ? MODE_IDLE : 0);
		return reg[r];
	}
	void wr(uint32_t r, uint32_t v)
	{
		t += 50;
		if (ones) return;
		if (!awake(r)) bad("register of a sleeping engine", r);
		if (r >= GSM) return pte(r, v);
		switch (r) {
		case FORCEWAKE_MT: masked(r, v); reg[FORCEWAKE_ACK] = reg[r] & 1; return;
		case RESET_CTL: masked(r, v & ~(RESET_READY << 16)); if (v == mEn(RESET_REQUEST) && !never) reg[r] |= RESET_READY; if (v == mDis(RESET_REQUEST)) reg[r] &= ~RESET_READY; return;
		case GDRST: if (!(v & GRDOM_RENDER)) return; if (!(reg[RESET_CTL] & RESET_READY)) bad("reset of an engine that isn't ready"); if (gdrstStuck) { reg[r] = v; return; } reset(); return;
		case RING_MI_MODE: case GFX_MODE: case RING_INSTPM: case CACHE_MODE_0: case CACHE_MODE_1: case GT_MODE: case HDC_CHICKEN0: case ROW_CHICKEN: case ROW_CHICKEN2: case HALF_SLICE_CHICKEN3: masked(r, v); break;
		case 0x4080: case 0x2220: case 0x2228: bad("a register of Haswell's", r); break;
		case RING_CTL: reg[r] = v; if (!(v & 1)) ctx = 0; break;
		default: reg[r] = v;
		}
		run();
	}
	bool alloc(uint32_t pages, HgtMem *m)
	{
		if (failAt >= 0 && allocs++ == failAt) return false;
		m->cpu = aligned_alloc(4096, pages * 4096ull); memset(m->cpu, 0, pages * 4096ull);
		m->bus = new uint64_t[pages]; m->pages = pages; m->handle = this;
		// directories of all clients differ above 4 GB only: whoever compares the low half takes one for the other
		uint64_t b = pages == 4 ? 0x7000 + (++nextDir % 120 << 32) : 0;
		while (pages == 4 && mem.count(b)) b = 0x7000 + (++nextDir % 120 << 32);
		for (uint32_t i = 0; i < pages; i++) { m->bus[i] = pages == 4 ? b + i * 4096 : (nextBus += 8192); mem[m->bus[i]] = (uint32_t *)((char *)m->cpu + i * 4096ull); }
		kept[m->cpu] = m->bus;
		live++;
		return true;
	}
	void free(HgtMem *m) { for (uint32_t i = 0; i < m->pages; i++) mem.erase(m->bus[i]); kept.erase(m->cpu); ::free(m->cpu); delete[] m->bus; live--; }
	~Sim() { for (auto &k : kept) { ::free(k.first); delete[] k.second; } }
	Sim(const Sim &) = delete;
	Sim() { reg[LCPLL_CTL] = LCPLL_LOCK; reg[RP_STATE_CAP] = 0x040810; reg[FF_THREAD_MODE] = 0; reg[PAT_LO] = 0x1234; reg[PAT_HI] = 0x5678; }
	static void say(void *c, const char *f, ...) { if (!((Sim *)c)->verbose) return; va_list a; va_start(a, f); printf("  hgt: "); vprintf(f, a); puts(""); va_end(a); }
	HgtOps ops()
	{
		HgtOps o = {};
		o.ctx = this;
		o.rd = [](void *c, uint32_t r) { return ((Sim *)c)->rd(r); };
		o.wr = [](void *c, uint32_t r, uint32_t v) { ((Sim *)c)->wr(r, v); };
		o.now = [](void *c) { return ((Sim *)c)->t += 20; };
		o.delay = [](void *c, uint32_t us) { Sim *s = (Sim *)c; s->t += us * 1000ull; if (!s->ones) s->run(); };
		o.alloc = [](void *c, uint32_t n, HgtMem *m) { return ((Sim *)c)->alloc(n, m); };
		o.free = [](void *c, HgtMem *m) { ((Sim *)c)->free(m); };
		o.read = [](void *c, uint64_t b, void *to) { uint32_t *p = ((Sim *)c)->page(b); if (p) memcpy(to, p, 4096); return p != nullptr; };
		o.random = [](void *c) { return (uint64_t)((Sim *)c)->rnd() << 32 | ((Sim *)c)->rnd(); };
		o.log = say;
		return o;
	}
};
