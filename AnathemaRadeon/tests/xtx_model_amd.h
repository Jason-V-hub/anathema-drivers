/* SPDX-License-Identifier: MIT */
/* Only the host discovery binary links these wrappers. Each fake buffer
 * has a unique synthetic GPU address and private storage. */
extern const unsigned xtx_payload_bytes;
static u64 ring_base;
static u32 scratch[2][524288] __attribute__((aligned(4096)));
static struct amdgpu_bo objects[2];
static u32 writeback[8 * AMDGPU_MAX_WB] __attribute__((aligned(4096)));
static unsigned allocations, releases;

int __wrap_amdgpu_bo_create_kernel(struct amdgpu_device *adev, unsigned long bytes, int align,
                                  u32 domain, struct amdgpu_bo **bo, u64 *va, void **ptr)
{
	if (adev != &gpu || allocations >= 2 || !bytes || bytes > sizeof(scratch[0]) ||
	    align != PAGE_SIZE || domain != AMDGPU_GEM_DOMAIN_GTT || !bo || !va || !ptr) return -EINVAL;
	unsigned i = allocations++;
	*bo = &objects[i];
	*va = ring_base + 4096 + i * sizeof(scratch[0]);
	*ptr = scratch[i];
	return 0;
}

void __wrap_amdgpu_bo_free_kernel(struct amdgpu_bo **bo, u64 *va, void **ptr)
{
	if (!bo || !va || !ptr || releases >= allocations ||
	    *bo != &objects[releases] || *ptr != scratch[releases] ||
	    *va != ring_base + 4096 + releases * sizeof(scratch[0])) {
		unexpected++;
		return;
	}
	releases++;
	*bo = NULL;
	*va = 0;
	*ptr = NULL;
}

/* CPU-only GART image for the two simulated kernel rings. No process
 * VA, physical page, table binding, TLB invalidation or GPU access. */
static const u64 ring_dma[2][2] = {
	{0x1110003000ULL, 0x2220007000ULL},
	{0x3330005000ULL, 0x4440001000ULL}
};
static u64 ring_ptes[516];

static int test_ring_gart(void)
{
	const u64 flags = AMDGPU_PTE_VALID | AMDGPU_PTE_SYSTEM |
	    AMDGPU_PTE_SNOOPED | AMDGPU_PTE_READABLE;
	/* One leading guard page, 2 MiB spacing, two pages and a guard. */
	static u64 expected[ARRAY_SIZE(ring_ptes)];
	CHECK(PAGE_SIZE == 4096 && flags == 0x27);
	memset(ring_ptes, 0xa4, sizeof(ring_ptes));
	memset(expected, 0xa4, sizeof(expected));
	for (unsigned i = 0; i < 2; ++i) {
		const struct amdgpu_ring *r = gpu.rings[i];
		const unsigned first = i ? 513 : 1;
		dma_addr_t dma[2] = {ring_dma[i][0], ring_dma[i][1]};
		CHECK(r && r->ring == scratch[i] && r->ring_size == 8192);
		CHECK(r->gpu_addr == ring_base + first * 4096ULL);
		amdgpu_gart_map(&gpu, r->gpu_addr - ring_base, 2, dma, flags, ring_ptes);
		expected[first] = ring_dma[i][0] | 0x27;
		expected[first + 1] = ring_dma[i][1] | 0x27;
		CHECK(!memcmp(ring_ptes, expected, sizeof(expected)) && !unexpected);
	}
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
		if (va < ring_base || (va - ring_base) / 4096 >= ARRAY_SIZE(ring_ptes))
			return false;
		u64 entry = ring_ptes[(va - ring_base) / 4096];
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
	ring_base = 0x12343ffff000ULL;
	gpu.wb.gpu_addr = 0x12345670000ULL;
	gpu.wb.num_wb = AMDGPU_MAX_WB;
	spin_lock_init(&gpu.wb.lock);
	amdgpu_gpu_recovery = 0;
	/* Deliberately invented indices. No physical doorbell is mapped. */
	gpu.doorbell_index.sdma_engine[0] = 12;
	gpu.doorbell_index.sdma_engine[1] = 14;
	CHECK(copy->version->funcs->sw_init && copy->version->funcs->sw_fini);
	CHECK(!copy->version->funcs->sw_init(copy));
	CHECK(gpu.num_rings == 2 && allocations == 2);
	CHECK(!test_ring_gart());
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
