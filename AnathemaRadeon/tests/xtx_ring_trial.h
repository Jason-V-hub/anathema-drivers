/* SPDX-License-Identifier: MIT */
/* Discovery executable only. Intercept the linked SDMA 6 ring self-test at
 * the doorbell. No forwarding, device mapping, MMIO or general packet executor. */
extern __typeof__(amdgpu_mm_wdoorbell64) __wrap_amdgpu_mm_wdoorbell64;

static struct {
	struct amdgpu_ring *ring;
	u64 origin;
	u32 slot;
	unsigned calls, writes;
	bool complete;
	unsigned long leased[ARRAY_SIZE(gpu.wb.used)];
	u32 expected[ARRAY_SIZE(writeback)];
} bell;

static void
shadow_ptr(u32 *image, u32 offset, u64 dwords)
{
	u64 bytes = dwords * 4;
	memcpy(image + offset, &bytes, sizeof(bytes));
}

static int
capture_test_write(struct amdgpu_device *adev, u32 index, u64 bytes)
{
	struct amdgpu_ring *r = bell.ring;
	u64 addr = gpu.wb.gpu_addr + 4ULL * bell.slot;
	u64 next = bell.origin + 16;

	CHECK(r && adev == &gpu && bell.calls == 0);
	CHECK(vm_wb_slot(addr, 4) && vm_wb_slot(r->rptr_gpu_addr, 8) && vm_wb_slot(r->wptr_gpu_addr, 8));
	CHECK(vm_lookup(r->gpu_addr) == (ring_dma[r->me][0] | 0x27));
	CHECK(vm_lookup(r->gpu_addr + 4096) == (ring_dma[r->me][1] | 0x27));
	++bell.calls;
	CHECK(index == 24 + 4 * r->me && bytes == 4 * next && r->wptr == next);
	CHECK(r->funcs->get_rptr(r) == bell.origin && r->funcs->get_wptr(r) == next);
	CHECK(!memcmp(bell.leased, gpu.wb.used, sizeof(bell.leased)));
	/* Require the newly allocated slot's initial marker and full 64-bit
	 * pointer to be visible at publication, before modeling any response. */
	CHECK(!memcmp(bell.expected, writeback, sizeof(writeback)));
	for (unsigned i = 0; i < 16; ++i) {
		u32 expected = 0;
		switch (i) {
		case 0: expected = 2; break; /* one linear WRITE */
		case 1: expected = (u32)addr; break;
		case 2: expected = addr >> 32; break;
		case 4: expected = 0xdeadbeef; break;
		case 5: if (gpu.sdma.instance[r->me].burst_nop) expected = 10u << 16; break;
		}
		CHECK(r->ring[(bell.origin + i) & r->buf_mask] == expected);
	}
	if (bell.complete) {
		/* Nothing from the packet is used as a host address. */
		writeback[bell.slot] = r->ring[(bell.origin + 4) & r->buf_mask];
		shadow_ptr(writeback, r->rptr_offs, next);
		bell.writes++;
	}
	return 0;
}

static int (*capture_copy)(struct amdgpu_device *, u32, u64);

void
__wrap_amdgpu_mm_wdoorbell64(struct amdgpu_device *adev, u32 index, u64 bytes)
{
	if (!sim.active || !capture_copy || capture_copy(adev, index, bytes)) unexpected++;
}
