/* SPDX-License-Identifier: MIT */
/* One exact host-only IB, never a bus address or a hardware completion. */
int discovery_payload_trial(const u32 *, const u64 *, unsigned, unsigned, unsigned *);

static struct {
	struct amdgpu_ring *ring;
	u64 pte[32], ib_pte, wb_pte;
	u32 ib[8], image[1024], mapped[2][1024];
	unsigned calls, completed, faults, copied, origin;
} publish;

static bool
trial_transfer(struct amdgpu_ring *r)
{
	const u32 *pages[4] = {0};
	u32 words[14];
	pages[2*r->me] = publish.mapped[0];
	pages[2*r->me+1] = publish.mapped[1];
	if (!ring_read_words(r, words, pages, publish.origin+8)) return false;
	const u64 ib = (u64)words[3] | ((u64)words[4] << 32);
	const u32 cookie = 0x58400000u | r->me;
	const u32 nop = gpu.sdma.instance[r->me].burst_nop ? 1u << 16 : 0;
	u32 shadow[1024];

	if (words[0] != nop || words[1] || words[2] != 4 ||
	    ib != 0x310000000ULL || words[5] != 8 || words[6] || words[7] ||
	    publish.ib_pte != (0x5500000027ULL + r->me * 4096) ||
	    words[8] != 0x30005 || words[12] != 6 || words[13]) return false;
	/* Preflight the fence against a private copy. A bad final destination
	 * page may not signal an earlier success in the host model. */
	memcpy(shadow, publish.image, sizeof(shadow));
	if (shadow[r->fence_offs] == cookie || !fence_store(r, words+8, publish.wb_pte, shadow))
		return false;
	if (discovery_payload_trial(publish.ib, publish.pte, r->me, cookie, &publish.copied)) return false;
	memcpy(publish.image, shadow, sizeof(shadow));
	publish.completed++;
	return true;
}

static int
trial_doorbell(struct amdgpu_device *adev, u32 index, u64 bytes)
{
	struct amdgpu_ring *r = publish.ring;
	u32 before[1024];
	unsigned n = publish.origin+16;
	const unsigned fence=n%2048, op=n-6;
	CHECK(r && adev == &gpu && index == 24+4*r->me && !publish.calls);
	++publish.calls;
	CHECK(bytes == (n+16)*4 && r->wptr == n+16 && r->funcs->get_wptr(r) == n+16);
	CHECK(r->funcs->get_rptr(r) == n-16);
	/* Freeze the two host pages as the model's view at publication. */
	memcpy(publish.mapped, r->ring, sizeof(publish.mapped));
	for (unsigned i=0; i<8; ++i)
		CHECK(r->ring[n-16+i] == (!i && gpu.sdma.instance[r->me].burst_nop ? 7u << 16 : 0));
	for (unsigned i=0; i<10; ++i)
		CHECK(r->ring[fence+6+i] == (!i && gpu.sdma.instance[r->me].burst_nop ? 9u << 16 : 0));
	memcpy(before, publish.image, sizeof(before));

	/* All adversarial trials observe the exact same published command. */
	for (unsigned i=0; i<32; ++i) {
		u64 saved = publish.pte[i];
		publish.pte[i] ^= (i < 16 ? 0x20 : 0x40);
		CHECK(!trial_transfer(r));
		publish.pte[i] = saved;
		publish.faults++;
	}
	u64 *targets[] = {&publish.pte[30], &publish.ib_pte, &publish.wb_pte,
	    &ring_ptes[(r->me ? 513 : 1)+op/1024], &ring_ptes[(r->me ? 513 : 1)+fence/1024]};
	const u64 flips[] = {0x20000000, 4096, 4096, 1, 0x20};
	for (unsigned i=0; i<ARRAY_SIZE(targets); ++i) {
		*targets[i] ^= flips[i];
		CHECK(!trial_transfer(r));
		*targets[i] ^= flips[i];
		publish.faults++;
	}
	for (unsigned i=0; i<8; ++i) {
		publish.ib[i] ^= 1;
		CHECK(!trial_transfer(r));
		publish.ib[i] ^= 1;
		publish.faults++;
	}
	/* With the producer intact, corrupt only the translated IB opcode
	 * and then only the translated fence opcode. */
	publish.mapped[op/1024][op%1024] ^= 1;
	CHECK(!trial_transfer(r));
	publish.mapped[op/1024][op%1024] ^= 1;
	publish.mapped[fence/1024][fence%1024] ^= 1;
	CHECK(!trial_transfer(r));
	publish.mapped[fence/1024][fence%1024] ^= 1;
	publish.faults += 2;
	CHECK(!publish.completed && !publish.copied && !memcmp(before, publish.image, sizeof(before)));
	/* Conversely, corrupt the producer after the snapshot. Only the
	 * translated pages and the published IB may supply commands now. */
	r->ring[op] ^= 1;
	r->ring[fence] ^= 1;
	CHECK(trial_transfer(r));
	r->ring[fence] ^= 1;
	r->ring[op] ^= 1;
	before[r->fence_offs] = 0x58400000u | r->me;
	CHECK(!memcmp(before, publish.image, sizeof(before)));
	CHECK(!trial_transfer(r) && publish.completed == 1 && publish.copied == 14);
	/* Publish into the fake writeback only after a validated copy. */
	writeback[r->fence_offs]=publish.image[r->fence_offs];
	shadow_ptr(writeback, r->rptr_offs, n+16);
	return 0;
}

static int
test_copy_publication(struct amdgpu_ring *r)
{
	static struct amdgpu_job job;
	static u32 saved[ARRAY_SIZE(writeback)];
	u32 producer[8] = {0};
	struct amdgpu_ib ib = { .ptr = producer, .gpu_addr = 0x310000000ULL };
	dma_addr_t dma[14], code = 0x5500000000ULL + r->me*4096, wb = 0x5550002000ULL;
	const u64 rd = AMDGPU_PTE_VALID | AMDGPU_PTE_SYSTEM | AMDGPU_PTE_SNOOPED | AMDGPU_PTE_READABLE;
	const u64 rw = rd | AMDGPU_PTE_WRITEABLE;
	CHECK(r->sched.ready && sim.active && r->me < 2 && r->buf_mask == 2047 && r->ring == scratch[r->me]);
	CHECK(r->fence_offs < ARRAY_SIZE(publish.image) && !capture_copy);
	memset(&publish, 0, sizeof(publish));
	memcpy(publish.image, writeback, sizeof(publish.image));
	for (unsigned i=0; i<2; ++i) {
		unsigned first=1+16*i;
		for (unsigned j=0; j<14; ++j)
			dma[j] = 0x5100000000ULL + 0x20000000ULL*r->me + (first+j)*0x11000ULL;
		amdgpu_gart_map(&gpu, first*4096, 14, dma, i ? rw : rd, publish.pte);
	}
	amdgpu_gart_map(&gpu, 0, 1, &code, rd, &publish.ib_pte);
	amdgpu_gart_map(&gpu, 0, 1, &wb, rw, &publish.wb_pte);
	amdgpu_emit_copy_buffer(&gpu, &ib, 0x120001000ULL, 0x230001000ULL, xtx_payload_bytes, 0);
	amdgpu_ring_pad_ib(r, &ib);
	CHECK(ib.length_dw == 8);
	memcpy(publish.ib, producer, sizeof(producer));
	producer[0] ^= 1;
	memcpy(saved, writeback, sizeof(saved));
	publish.origin = 16;
	CHECK(r->wptr==publish.origin && r->funcs->get_rptr(r)==r->wptr && r->funcs->get_wptr(r)==r->wptr);
	CHECK(!amdgpu_ring_alloc(r, 32));
	r->funcs->insert_nop(r, 8);
	r->funcs->emit_ib(r, &job, &ib, 0);
	r->funcs->emit_fence(r, r->fence_gpu_addr, 0x58400000u | r->me, AMDGPU_FENCE_FLAG_INT);
	CHECK(r->wptr == publish.origin+22 && !unexpected);
	publish.ring = r;
	capture_copy = trial_doorbell;
	amdgpu_ring_commit(r);
	capture_copy = NULL;
	publish.ring = NULL;
	CHECK(!unexpected && publish.calls == 1 && publish.completed == 1 && publish.faults == 47);
	CHECK(r->wptr==48 && r->funcs->get_rptr(r)==48 && r->funcs->get_wptr(r)==48);
	shadow_ptr(saved, r->rptr_offs, 48);
	shadow_ptr(saved, r->wptr_offs, 48);
	saved[r->fence_offs] = 0x58400000u | r->me;
	CHECK(!memcmp(writeback, saved, sizeof(saved)));
	printf("CPU only: %s committed post-start IB, rejected %u faults and duplicate, modeled %u guarded bytes and one private fence\n",
	    r->name, publish.faults, xtx_payload_bytes);
	return 0;
}
