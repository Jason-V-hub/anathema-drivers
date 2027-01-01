/* SPDX-License-Identifier: MIT */
/* Only the host discovery binary links these wrappers. Each fake buffer
 * has a unique synthetic GPU address and private storage. */
extern const unsigned xtx_payload_bytes;
static u64 ring_base;
/* The modeled GPU stride is independent of the two-page CPU allocation. */
static u32 scratch[2][2048] __attribute__((aligned(4096)));
static u64 ring_va(unsigned i) { return ring_base + 4096 + i * 0x200000ULL; }
static bool ring_output(unsigned i, struct amdgpu_bo **bo, u64 *va, void **ptr)
{
	if (i >= 2) return false;
	struct amdgpu_ring *r = &gpu.sdma.instance[i].ring;
	return bo == &r->ring_obj && va == &r->gpu_addr && ptr == (void **)&r->ring;
}
static struct amdgpu_bo objects[2];
static u32 writeback[8 * AMDGPU_MAX_WB] __attribute__((aligned(4096)));
static unsigned allocations, releases;

int __wrap_amdgpu_bo_create_kernel(struct amdgpu_device *adev, unsigned long bytes, int align,
                                  u32 domain, struct amdgpu_bo **bo, u64 *va, void **ptr)
{
	if (adev != &gpu || allocations >= 2 || bytes != sizeof(scratch[0]) ||
	    align != PAGE_SIZE || domain != AMDGPU_GEM_DOMAIN_GTT ||
	    !ring_output(allocations, bo, va, ptr) || *bo || *va || *ptr) return -EINVAL;
	unsigned i = allocations++;
	*bo = &objects[i];
	*va = ring_va(i);
	*ptr = scratch[i];
	return 0;
}

void __wrap_amdgpu_bo_free_kernel(struct amdgpu_bo **bo, u64 *va, void **ptr)
{
	if (releases >= allocations || !ring_output(releases, bo, va, ptr) ||
	    *bo != &objects[releases] || *ptr != scratch[releases] ||
	    *va != ring_va(releases)) {
		unexpected++;
		return;
	}
	releases++;
	*bo = NULL;
	*va = 0;
	*ptr = NULL;
}

/* VMID zero in the CPU model. Map both rings, shared writeback, both
 * command buffers and both guarded pairs in a single 4 MiB aperture. */
static const u64 ring_dma[2][2] = {
	{0x1110003000ULL, 0x2220007000ULL},
	{0x3330005000ULL, 0x4440001000ULL}
};
enum { VM_PAGES = 1024, VM_WB = 16, VM_IB = 32, VM_FIRST = 64, VM_STRIDE = 64 };
static u64 ring_ptes[VM_PAGES] __attribute__((aligned(4096)));
#include "xtx_backing_trial.h"

static u64 vm_va(unsigned slot) { return ring_base + 4096ULL * slot; }
static unsigned vm_ib(unsigned me) { return VM_IB + 2 * me; }
static unsigned vm_pair(unsigned me) { return VM_FIRST + VM_STRIDE * me; }

static u64 vm_lookup(u64 va)
{
	if (va < ring_base || (va - ring_base) / 4096 >= VM_PAGES) return 0;
	return ring_ptes[(va - ring_base) / 4096];
}

static bool vm_wb_slot(u64 va, unsigned bytes)
{
	return bytes && bytes <= 4096 && va >= gpu.wb.gpu_addr &&
	       va - gpu.wb.gpu_addr <= 4096 - bytes && vm_lookup(va) == 0x5550002067ULL;
}

static int test_ring_gart(void)
{
	const u64 rd = AMDGPU_PTE_VALID | AMDGPU_PTE_SYSTEM |
	    AMDGPU_PTE_SNOOPED | AMDGPU_PTE_READABLE;
	const u64 rw = rd | AMDGPU_PTE_WRITEABLE;
	static u64 expected[VM_PAGES];
	dma_addr_t wb = 0x5550002000ULL;
	CHECK(PAGE_SIZE == 4096 && rd == 0x27 && rw == 0x67 && !(ring_base & 0x3fffff));
	CHECK(gpu.wb.gpu_addr == vm_va(VM_WB));
	memset(ring_ptes, 0, sizeof(ring_ptes));
	memset(expected, 0, sizeof(expected));
	amdgpu_gart_map(&gpu, VM_WB * 4096, 1, &wb, rw, ring_ptes);
	expected[VM_WB] = 0x5550002067ULL;
	for (unsigned i = 0; i < 2; ++i) {
		struct amdgpu_ring *r = gpu.rings[i];
		const unsigned first = i ? 513 : 1;
		dma_addr_t dma[2] = {ring_dma[i][0], ring_dma[i][1]};
		dma_addr_t code = 0x5500000000ULL + i * 4096;
		CHECK(r && r->ring == scratch[i] && r->ring_size == 8192);
		CHECK(r->gpu_addr == vm_va(first));
		amdgpu_gart_map(&gpu, r->gpu_addr - ring_base, 2, dma, rd, ring_ptes);
		expected[first] = ring_dma[i][0] | 0x27;
		expected[first + 1] = ring_dma[i][1] | 0x27;
		amdgpu_gart_map(&gpu, vm_ib(i)*4096, 1, &code, rd, ring_ptes);
		expected[32 + 2*i] = code | 0x27;
		for (unsigned side = 0; side < 2; ++side) {
			dma_addr_t frames[14];
			const unsigned slot = 1 + side * 16;
			for (unsigned j = 0; j < 14; ++j) {
				frames[j] = backing[2*i+side].dma[((j+1)*13)%16];
				expected[64+64*i+slot+j] = owned[i].dma[slot+j] | (side ? 0x67 : 0x27);
			}
			amdgpu_gart_map(&gpu, (vm_pair(i)+slot)*4096, 14, frames, side ? rw : rd, ring_ptes);
		}
		CHECK(vm_wb_slot(r->rptr_gpu_addr, 8) && vm_wb_slot(r->wptr_gpu_addr, 8));
		CHECK(vm_wb_slot(r->fence_gpu_addr, 4));
	}
	CHECK(!memcmp(ring_ptes, expected, sizeof(expected)) && !unexpected);
	CHECK(backing_mapped() && backing_bytes(0));
	CHECK(!vm_lookup(ring_base - 1) && !vm_lookup(vm_va(VM_PAGES)) && !vm_lookup(UINT64_MAX));
	CHECK(!vm_wb_slot(gpu.wb.gpu_addr + 4092, 8) && !vm_wb_slot(gpu.wb.gpu_addr - 4, 4));
	ring_ptes[VM_WB] ^= 0x40;
	CHECK(!vm_wb_slot(gpu.wb.gpu_addr, 4));
	ring_ptes[VM_WB] ^= 0x40;
	printf("CPU only: GART encoded four discontiguous ring pages with intact guards\n");
	return 0;
}

/* Decode only the synthetic kernel-ring pages. Resolve backing by DMA
 * address and verify ownership separately before touching CPU storage. */
static bool ring_read_words(const struct amdgpu_ring *r, u32 words[14], const u32 *pages[4], unsigned start)
{
	for (unsigned i = 0; i < 14; ++i) {
		unsigned word = (start + i) % 2048;
		u64 va = r->gpu_addr + word * 4ULL;
		u64 entry = vm_lookup(va);
		if ((entry & 4095) != 0x27) return false;
		unsigned page;
		for (page = 0; page < 4; ++page)
			if ((entry & ~4095ULL) == ring_dma[page / 2][page % 2]) break;
		if (page == 4 || page / 2 != r->me || page % 2 != word / 1024)
			return false;
		words[i] = pages[page][(va & 4095) / 4];
	}
	return true;
}

static bool fence_store(const struct amdgpu_ring *r, const u32 *packet, u64 pte, u32 *image)
{
	u64 addr = packet[1] | ((u64)packet[2] << 32);
	if ((packet[0] & 255) != 5 || packet[3] != (0x58400000u | r->me) ||
	    addr < gpu.wb.gpu_addr || addr - gpu.wb.gpu_addr >= 4096 || (addr & 3) ||
	    pte != (0x5550002000ULL | 0x67)) return false;
	unsigned slot = (addr - gpu.wb.gpu_addr) / 4;
	if (slot != r->fence_offs) return false;
	image[slot] = packet[3];
	return true;
}

#include "xtx_ring_trial.h"
#include "xtx_publish_trial.h"
#include "xtx_sdma_init_trial.h"

static int test_model(struct amdgpu_ip_block *copy)
{
	const u32 first[4] = {0x1260, 0x5001, 0x5002, 0x5003};
	const u32 second[4] = {0x1260, 0x9001, 0x9002, 0x9003};
	CHECK(amdgpu_ip_version(&gpu, GC_HWIP, 0) == IP_VERSION(11, 0, 0));
	CHECK(amdgpu_ip_version(&gpu, SDMA0_HWIP, 0) == IP_VERSION(6, 0, 0));
	CHECK(amdgpu_ip_version(&gpu, SDMA1_HWIP, 0) == IP_VERSION(6, 0, 0));
	CHECK(gpu.reg_offset[SDMA0_HWIP][0] && gpu.reg_offset[SDMA1_HWIP][0]);
	CHECK(!memcmp(gpu.reg_offset[SDMA0_HWIP][0], first, sizeof(first)));
	CHECK(!memcmp(gpu.reg_offset[SDMA1_HWIP][0], second, sizeof(second)));
	CHECK(copy->adev == &gpu && !discovery_requests && !unexpected && !gpu.num_rings);
	CHECK(!copy->status.sw && !copy->status.hw && gpu.sdma.num_instances == 2);
	CHECK(copy->version->funcs->early_init && !copy->version->funcs->early_init(copy));
	CHECK(discovery_requests == 1 && gpu.sdma.instance[0].fw);
	CHECK(gpu.sdma.instance[0].ring.funcs && gpu.sdma.instance[1].ring.funcs);
	gpu.wb.wb = writeback;
	/* Exercise the high DWORD of both kinds of address in the model. */
	ring_base = 0x123440000000ULL;
	gpu.wb.gpu_addr = vm_va(VM_WB);
	gpu.wb.num_wb = AMDGPU_MAX_WB;
	spin_lock_init(&gpu.wb.lock);
	amdgpu_gpu_recovery = 0;
	/* Deliberately invented indices. No physical doorbell is mapped. */
	gpu.doorbell_index.sdma_engine[0] = 12;
	gpu.doorbell_index.sdma_engine[1] = 14;
	CHECK(copy->version->funcs->sw_init && copy->version->funcs->sw_fini);
	CHECK(!copy->version->funcs->sw_init(copy));
	CHECK(gpu.num_rings == 2 && allocations == 2);
	CHECK(!backing_prepare(ALL_PAGES) && !test_ring_gart());
	for (unsigned i = 0; i < 2; ++i) {
		struct amdgpu_ring *r = gpu.rings[i];
		CHECK(r == &gpu.sdma.instance[i].ring && r->ring_obj == &objects[i]);
		CHECK(r->ring == scratch[i] && r->ring_size && r->me == i);
		CHECK(r->fence_drv.initialized && !r->sched.ready);
		CHECK(r->use_doorbell && r->doorbell_index == 24 + 4*i);
		CHECK(r->wptr_offs != r->rptr_offs && r->fence_offs != r->rptr_offs);
		printf("CPU only: %s, %u bytes, fence initialized, scheduler offline\n", r->name, r->ring_size);
	}
	CHECK(gpu.rings[0]->fence_gpu_addr != gpu.rings[1]->fence_gpu_addr);
	CHECK(!test_linked_start(copy));
	CHECK(!sim.active && !sim.pending && sim.halted == 3 && sim.disabled == 15);
	CHECK(backing_mapped() && backing_bytes(discovery_model == START_BOTH ? 3 : 0));
	memset(ring_ptes, 0, sizeof(ring_ptes));
	CHECK(!backing_drop() && !backing_count && !backing_valid());
	printf("CPU TT: 64 pages, 56 mapped, 8 guards absent, both pairs checked and released after halt\n");
	amdgpu_fence_driver_sw_fini(&gpu);
	CHECK(!copy->version->funcs->sw_fini(copy));
	CHECK(releases == allocations);
	for (unsigned i = 0; i < ARRAY_SIZE(gpu.rings); ++i)
		CHECK(!gpu.rings[i]);
	for (unsigned i = 0; i < 2; ++i) {
		struct amdgpu_ring *r = &gpu.sdma.instance[i].ring;
		CHECK(!r->ring_obj && !r->ring && !r->gpu_addr && !gpu.sdma.instance[i].fw);
	}
	CHECK(ready == 1 && size_reads == 1 && copies == 1 && fb_reads == 1 && !unexpected);
	CHECK(!copy->status.sw && !copy->status.hw && discovery_requests == 1);
	return 0;
}
