/* SPDX-License-Identifier: MIT */
/* One exact host-only IB, never a bus address or a hardware completion. */

static struct {
	struct amdgpu_ring *ring;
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
	    ib != vm_va(vm_ib(r->me)) || words[5] != 8 || words[6] || words[7] ||
	    vm_lookup(ib) != (0x5500000027ULL + r->me * 4096) ||
	    words[8] != 0x30005 || words[12] != 6 || words[13]) return false;
	/* Preflight the fence against a private copy. A bad final destination
	 * page may not signal an earlier success in the host model. */
	memcpy(shadow, publish.image, sizeof(shadow));
	const u64 addr = (u64)words[9] | (u64)words[10] << 32;
	if (!vm_wb_slot(addr, 4) || shadow[r->fence_offs] == cookie || !fence_store(r, words+8, vm_lookup(addr), shadow))
		return false;
	if (!backing_valid() || discovery_payload_trial(publish.ib, ring_ptes, ring_base, r->me,
	    cookie, &publish.copied, &owned[r->me])) return false;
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

	const unsigned prior = (1u << r->me)-1;
	CHECK(backing_mapped() && backing_bytes(prior));
	/* All adversarial trials observe the exact same published command. */
	u64 *pair = &ring_ptes[vm_pair(r->me)];
	for (unsigned i=0; i<32; ++i) {
		u64 saved = pair[i];
		pair[i] ^= (i < 16 ? 0x20 : 0x40);
		CHECK(!trial_transfer(r));
		pair[i] = saved;
		publish.faults++;
	}
	u64 *targets[] = {&pair[30], &ring_ptes[vm_ib(r->me)], &ring_ptes[VM_WB],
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
	/* All six replacements point at valid storage belonging to the
	 * other engine. Access bits alone cannot establish ownership. */
	const unsigned other = 1u - r->me;
	const unsigned page = op / 1024;
	const unsigned own_slots[] = {vm_ib(r->me), vm_pair(r->me)+1, vm_pair(r->me)+30,
	    1 + 512*r->me + page};
	const unsigned peer_slots[] = {vm_ib(other), vm_pair(other)+1, vm_pair(other)+30,
	    1 + 512*other + page};
	for (unsigned i = 0; i < ARRAY_SIZE(own_slots); ++i) {
		u64 *entry = &ring_ptes[own_slots[i]], saved = *entry;
		*entry = ring_ptes[peer_slots[i]];
		CHECK(*entry != saved && (*entry & 4095) == (saved & 4095) && !trial_transfer(r));
		*entry = saved;
		++publish.faults;
	}
	u32 src = publish.ib[3], dst = publish.ib[5];
	publish.ib[3] = (u32)vm_va(vm_pair(other)+1);
	publish.ib[5] = (u32)vm_va(vm_pair(other)+17);
	CHECK(!trial_transfer(r));
	publish.ib[3] = src;
	publish.ib[5] = dst;
	u32 *slot = &publish.mapped[fence/1024][fence%1024 + 1], address = *slot;
	*slot = (u32)gpu.rings[other]->fence_gpu_addr;
	CHECK(*slot != address && !trial_transfer(r));
	*slot = address;
	publish.faults += 2;
	/* With the producer intact, corrupt only the translated IB opcode
	 * and then only the translated fence opcode. The wrap case spans two pages. */
	publish.mapped[op/1024][op%1024] ^= 1;
	CHECK(!trial_transfer(r));
	publish.mapped[op/1024][op%1024] ^= 1;
	publish.mapped[fence/1024][fence%1024] ^= 1;
	CHECK(!trial_transfer(r));
	publish.mapped[fence/1024][fence%1024] ^= 1;
	publish.faults += 2;
	CHECK(!publish.completed && !publish.copied && !memcmp(before, publish.image, sizeof(before)));
	CHECK(backing_mapped() && backing_bytes(prior));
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
	CHECK(backing_bytes(prior | (1u << r->me)));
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
	struct amdgpu_ib ib = { .ptr = producer, .gpu_addr = vm_va(vm_ib(r->me)) };
	CHECK(r->sched.ready && sim.active && r->me < 2 && r->buf_mask == 2047 && r->ring == scratch[r->me]);
	CHECK(r->fence_offs < ARRAY_SIZE(publish.image) && !capture_copy);
	memset(&publish, 0, sizeof(publish));
	memcpy(publish.image, writeback, sizeof(publish.image));
	const unsigned pair = vm_pair(r->me);
	amdgpu_emit_copy_buffer(&gpu, &ib, vm_va(pair+1), vm_va(pair+17), xtx_payload_bytes, 0);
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
	CHECK(!unexpected && publish.calls == 1 && publish.completed == 1 && publish.faults == 53);
	CHECK(r->wptr==48 && r->funcs->get_rptr(r)==48 && r->funcs->get_wptr(r)==48);
	shadow_ptr(saved, r->rptr_offs, 48);
	shadow_ptr(saved, r->wptr_offs, 48);
	saved[r->fence_offs] = 0x58400000u | r->me;
	CHECK(!memcmp(writeback, saved, sizeof(saved)));
	printf("CPU only: %s committed post-start IB, rejected %u faults and duplicate, modeled %u guarded bytes and one private fence\n",
	    r->name, publish.faults, xtx_payload_bytes);
	return 0;
}
