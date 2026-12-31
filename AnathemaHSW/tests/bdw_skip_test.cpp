// What the simulated Broadwell does with a real driver's commands while `skip` is on, and that it refuses them as ever while it is off. SPDX-License-Identifier: MIT
#include "bdw_sim.h"
#include <memory>

static int checks, failed;
#define OK(x) do { checks++; if (!(x)) { failed++; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

enum : uint32_t { AT = 0x10000, OUT = 0x20000, RO = 0x21000, GONE = 0x30000 };
struct Rig {
	std::unique_ptr<Sim> sp{new Sim}; Sim &s = *sp;
	HgtMem dir = {}, table = {}, page[3] = {};
	Rig(bool skip)
	{
		s.skip = skip; s.units = 0;
		s.alloc(4, &dir); s.alloc(1, &table);
		for (HgtMem &m : page) s.alloc(1, &m);
		for (uint32_t i = 0; i < 4; i++) { s.reg[0x2270 + i * 8] = (uint32_t)dir.bus[i]; s.reg[0x2274 + i * 8] = (uint32_t)(dir.bus[i] >> 32); }
		s.reg[GFX_MODE] = PPGTT_ENABLE;
		((uint64_t *)dir.cpu)[0] = table.bus[0] | 3;
		for (uint32_t i = 0; i < 4; i++) s.holdDirs(0x2270 + i * 8);               // loaded, as a write from the ring would do it
		uint64_t *t = (uint64_t *)table.cpu;
		t[AT >> 12] = page[0].bus[0] | 3; t[OUT >> 12] = page[1].bus[0] | 3; t[RO >> 12] = page[2].bus[0] | 1;
		memset(page[1].cpu, 0xee, 4096);
	}
	~Rig() { s.free(&dir); s.free(&table); for (HgtMem &m : page) s.free(&m); }
	uint32_t out(uint32_t i) { return ((uint32_t *)page[1].cpu)[i]; }
	uint32_t n(const char *w) { return s.skipped.count(w) ? s.skipped[w] : 0; }
	void run(std::vector<uint32_t> c) { c.push_back(OP_BATCH_END << 23); memcpy(page[0].cpu, c.data(), c.size() * 4); s.batch(AT); }
};
static void add(std::vector<uint32_t> &c, std::vector<uint32_t> x, uint32_t dwords = 0) { x.resize(std::max<size_t>(x.size(), dwords)); c.insert(c.end(), x.begin(), x.end()); }
static const uint32_t NONE = 0xeeeeeeee;
static std::vector<uint32_t> store(uint32_t i, uint32_t v) { return {OP_STORE_DW << 23 | 2, OUT + i * 4, 0, v}; }
// a command that must end the batch: what stands before it is done, what stands behind it is not
static void refused(std::vector<uint32_t> x, int violations = 1, int faults = 0)
{
	Rig r(true); std::vector<uint32_t> c;
	add(c, store(0, 1)); add(c, x); add(c, store(1, 2));
	r.run(c);
	OK(r.s.violations == violations); OK(r.s.faults == faults); OK(r.s.hung); OK(r.s.batches == 0); OK(r.out(0) == 1); OK(r.out(1) == NONE);
}

int main()
{
	for (uint32_t h : {0x680b0001u, 0x78080003u, 0x7b000005u}) { Rig r(false); r.run({h, 0, 0, 0, 0, 0, 0}); OK(r.s.violations == 1); OK(r.s.hung); OK(r.s.skipped.empty()); }        // off: as ever

	Rig r(true); std::vector<uint32_t> c;
	add(c, {0x69040000}); add(c, {0x680b0001});
	add(c, {0x6101000e}, 16); add(c, {0x78080003}, 5); add(c, {0x7809000b}, 13); add(c, {0x79170101}, 0x103);
	add(c, store(0, 1)); add(c, {0x7b000005}, 7); add(c, {0x7105000d}, 15);
	add(c, {PIPE_CONTROL, PC_CS_STALL}, 6);
	add(c, {PIPE_CONTROL, PC_CS_STALL | 1 << 14, OUT + 8, 0, 5, 6});
	add(c, {PIPE_CONTROL, PC_CS_STALL | 2 << 14, OUT + 16, 0, 0, 0}); add(c, {PIPE_CONTROL, PC_CS_STALL | 3 << 14, OUT + 24, 0, 0, 0});
	add(c, {OP_STORE_DW << 23 | 1 << 21 | 3, OUT + 32, 0, 7, 8});
	add(c, {OP_LRI << 23 | 3, GPR, 11, GPR + 4, 12}); add(c, {OP_SRM << 23 | 2, GPR, OUT + 40, 0}); add(c, {OP_SRM << 23 | 2, GPR + 4, OUT + 44, 0});
	add(c, {0x2eu << 23 | 3, OUT + 48, 0, OUT, 0});                                     // copies what the first store wrote
	add(c, {OP_LRM << 23 | 2, GPR + 8, OUT + 8, 0}); add(c, {0x2au << 23 | 1, GPR + 8, GPR + 12}); add(c, {OP_SRM << 23 | 2, GPR + 12, OUT + 52, 0});
	add(c, {0x1cu << 23 | 1 << 15 | 4 << 12 | 2, 1, OUT, 0});                           // is there already
	add(c, {0x1au << 23 | 1, 0, 0}); add(c, {OP_SRM << 23 | 2, GPR, OUT + 56, 0});       // arithmetic is not done: its result is not written
	add(c, {OP_SRM << 23 | 2, 0x2358, OUT + 60, 0}); add(c, {OP_SRM << 23 | 1 << 21 | 2, GPR, OUT + 64, 0});
	r.run(c);
	OK(!r.s.violations); OK(!r.s.faults); OK(!r.s.hung); OK(r.s.batches == 1);
	const uint32_t want[] = {1, NONE, 5, 6, NONE, NONE, NONE, NONE, 7, 8, 11, 12, 1, 5, NONE, NONE, NONE};
	for (uint32_t i = 0; i < sizeof want / 4; i++) OK(r.out(i) == want[i]);
	OK(r.n("PIPELINE_SELECT") == 1); OK(r.n("3DPRIMITIVE") == 1); OK(r.n("GPGPU_WALKER") == 1); OK(r.n("3DSTATE_SO_DECL_LIST") == 1); OK(r.n("MI_MATH") == 1);
	OK(r.n("PIPE_CONTROL (time, NOT written)") == 1); OK(r.n("PIPE_CONTROL (samples, NOT written)") == 1);
	OK(r.n("MI_STORE_REGISTER_MEM (of a value nobody computed, NOT written)") == 2); OK(r.n("MI_STORE_REGISTER_MEM (under a condition nobody computed, NOT written)") == 1);

	refused({0x69010000}); refused({0x78100006, 0, 0, 0, 0, 0, 0, 0}); refused({0x78080004, 0, 0, 0, 0, 0}); refused({0x71000000, 0});         // not in the lists, or not that long
	refused({0x7a000005, 0, 0, 0, 0, 0, 0}); refused({OP_BATCH_START << 23 | MI_BATCH_PPGTT | 1, AT, 0}); refused({OP_STORE_DW << 23 | MI_GLOBAL_GTT | 2, OUT, 0, 9});
	refused({0x1cu << 23 | 1 << 15 | 4 << 12 | 2, 77, OUT, 0}); refused({0x10u << 23});
	refused({OP_STORE_DW << 23 | 2, GONE, 0, 9}, 0, 1);
	Rig w(true); w.run({OP_STORE_DW << 23 | 2, RO, 0, 9}); OK(w.s.roWrites == 1); OK(!*(uint32_t *)w.page[2].cpu);
	printf("bdw_skip: %d checks, %d failed\n", checks, failed);
	return failed != 0;
}
