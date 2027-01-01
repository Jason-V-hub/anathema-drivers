/* SPDX-License-Identifier: MIT */
/* Userspace only. Replace the SDMA object in this binary to get its
 * file-local operations. No firmware, PCI device, MMIO or job submission. */
#include "sdma_v6_0.c"
#include "ih_v6_0.h"

int xkpi_init(int);
#define CHECK(c) do { if (!(c)) { printf("IH6 test failed at %d: %s\n", __LINE__, #c); return 1; } } while (0)

enum { CLIENT = SOC21_IH_CLIENTID_GFX, TRAP_ID = GFX_11_0_0__SRCID__SDMA_TRAP };
_Static_assert(CLIENT == 10 && TRAP_ID == 49, "GFX11 SDMA vectors");

static struct amdgpu_device card;
_Static_assert(AMDGPU_NAVI10_DOORBELL_IH == 0x178, "SOC21 IH slot");
static u32 cell[] = {0x12345678, 0, 0x87654321};
static unsigned writes;
static struct dma_fence *pending[2];
static u32 packet[2][8], wb[2], slots[32], head, tail;
static bool expect_empty;
static unsigned queued, consumed, wraps, errors, first, acknowledgements;

static int check_pair(unsigned mask);

u32 __wrap_amdgpu_device_rreg(struct amdgpu_device *d, u32 reg, u32 flags)
{
	++errors;
	return 0;
}

void __wrap_amdgpu_device_wreg(struct amdgpu_device *d, u32 reg, u32 value, u32 flags)
{
	++errors;
}

/* No 64-bit producer doorbell belongs in this IRQ-only fixture. */
void __wrap_amdgpu_mm_wdoorbell64(struct amdgpu_device *d, u32 index, u64 value)
{
	++errors;
}

/* The decoder takes 32-byte vectors and advances a byte offset. */
static void enqueue(unsigned client, unsigned source, unsigned ring_id)
{
	if (queued - consumed >= 3 || tail >= sizeof slots || (tail & 31)) {
		++errors;
		return;
	}
	slots[tail/4] = cpu_to_le32(client | (source << 8) | (ring_id << 16));
	slots[tail/4+1] = cpu_to_le32(++queued);
	tail = (tail + 32) & (sizeof slots - 1);
}

/* The first valid trap must retire only its own fence. Append a second
 * trap during acknowledgement. One process call must handle both. */
void __wrap_amdgpu_mm_wdoorbell(struct amdgpu_device *d, u32 index, u32 value)
{
	/* Linked IH6 publishes a byte offset to RAM, then a 32-bit doorbell.
	 * Two vectors, empty pass, two singles, trap and restart, last pair. */
	static const u32 offsets[] = {64, 64, 96, 0, 32, 64, 0};
	struct amdgpu_ih_ring *ih = &card.irq.ih;
	if (d != &card || card.rmmio || card.doorbell.cpu_addr || !card.no_hw_access ||
	    !ih->enabled || !ih->use_doorbell || ih->doorbell_index != index || index != 0x2f0 ||
	    ih->wptr_cpu != &tail || ih->rptr_cpu != &cell[1] || value != cell[1] || value != ih->rptr ||
	    ih->ring != slots || ih->ring_size != sizeof slots || ih->ptr_mask != sizeof slots - 1 ||
	    cell[0] != 0x12345678 || cell[2] != 0x87654321 ||
	    writes >= ARRAY_SIZE(offsets) || value != offsets[writes] || expect_empty != (writes == 1)) {
		++errors;
		return;
	}
	++writes;
	unsigned bytes = (queued - consumed) * 32;
	if (expect_empty) {
		if (bytes || ih->rptr != tail || tail != head || ih->processed_timestamp != queued)
			++errors;
		expect_empty = false;
		return;
	}
	if (ih->rptr != tail || !bytes || bytes >= sizeof slots ||
	    tail != ((head + bytes) & (sizeof slots - 1)) ||
	    ih->processed_timestamp != queued) {
		++errors;
		return;
	}
	if (head + bytes >= sizeof slots) ++wraps;
	head = ih->rptr;
	consumed = queued;
	++acknowledgements;
	if (consumed == 5) {
		if (check_pair(1u << first)) ++errors;
		enqueue(CLIENT, TRAP_ID, (1-first) << 4);
	}
}

static int drain(void)
{
	struct amdgpu_ih_ring *ih = &card.irq.ih;
	/* Even an empty pass has to store the unchanged pointer again. */
	cell[1] = ~0u;
	CHECK(amdgpu_ih_process(&card, ih) == IRQ_HANDLED);
	CHECK(cell[1] == ih->rptr && cell[0] == 0x12345678 && cell[2] == 0x87654321);
	CHECK(!errors && head == tail && head == ih->rptr && consumed == queued);
	return 0;
}

static int prepare(unsigned i)
{
	struct amdgpu_ring *r = &card.sdma.instance[i].ring;
	struct amdgpu_fence_driver *d = &r->fence_drv;
	u32 *words = packet[i];
	card.rings[i] = r;
	r->adev = &card;
	r->idx = i;
	r->num_hw_submission = 2;
	r->ring = words;
	r->buf_mask = r->ptr_mask = 7;
	r->count_dw = 6;
	r->fence_cpu_addr = &wb[i];
	r->fence_gpu_addr = 0x123400000000ULL + 4*i; /* packet data only */
	CHECK(!amdgpu_fence_driver_init_ring(r));
	CHECK(!amdgpu_fence_driver_start_ring(r, &card.sdma.trap_irq, AMDGPU_SDMA_IRQ_INSTANCE0 + i));
	CHECK(!amdgpu_fence_emit(r, &pending[i], NULL, 0));
	CHECK(r->wptr == 6 && !r->count_dw && !words[6] && !words[7]);
	CHECK(words[0] == 0x30005 && words[1] == 4*i && words[2] == 0x1234 &&
	    words[3] == 1 && words[4] == 6 && !words[5]);
	CHECK(d->initialized && d->fences[1] == pending[i] && pending[i]->seqno == 1);
	return 0;
}

static int check_pair(unsigned mask)
{
	for (unsigned i = 0; i < 2; ++i) {
		struct amdgpu_fence_driver *d = &card.rings[i]->fence_drv;
		int done = (mask >> i) & 1;
		CHECK(atomic_read(&d->last_seq) == done && d->sync_seq == 1);
		CHECK(d->fences[1] == (done ? NULL : pending[i]));
		CHECK(dma_fence_is_signaled(pending[i]) == done && dma_fence_get_status(pending[i]) == done);
	}
	return 0;
}

int main(int argc, char **argv)
{
	first = argc == 2;
	if (argc > 2 || (first && strcmp(argv[1], "reverse"))) return 2;
	CHECK(!xkpi_init(0) && !errors);
	card.no_hw_access = true;
	card.sdma.num_instances = 2;
	sdma_v6_0_set_ring_funcs(&card);
	sdma_v6_0_set_irq_funcs(&card);
	CHECK(!amdgpu_irq_add_id(&card, CLIENT, TRAP_ID, &card.sdma.trap_irq));
	CHECK(!prepare(0) && !prepare(1) && !check_pair(0));
	CHECK(pending[0] != pending[1] && pending[0]->context != pending[1]->context);

	struct amdgpu_ip_block block = { .adev = &card, .version = &ih_v6_0_ip_block };
	CHECK(!block.version->funcs->early_init(&block));
	struct amdgpu_ih_ring *ih = &card.irq.ih;
	CHECK(card.irq.ih_funcs && !card.kfd.dev && !card.pdev && !card.rmmio && !ih->enabled);
	CHECK(card.irq.ih_funcs->set_rptr && !card.doorbell.cpu_addr && !amdgpu_sriov_vf(&card));
	/* Supply ring zero's synthetic slot without entering IH hardware init. */
	ih->use_doorbell = true;
	ih->doorbell_index = AMDGPU_NAVI10_DOORBELL_IH << 1;
	ih->ring = slots;
	ih->ring_size = sizeof slots;
	ih->ptr_mask = sizeof slots - 1;
	ih->wptr_cpu = &tail;
	ih->rptr_cpu = &cell[1];
	init_waitqueue_head(&ih->wait_process);
	enqueue(CLIENT, TRAP_ID, 0);
	CHECK(amdgpu_ih_process(&card, ih) == IRQ_NONE && !consumed && !ih->rptr);
	CHECK(!errors && !writes && !cell[1]);
	enqueue(CLIENT, TRAP_ID, 0x10);
	ih->enabled = true;
	CHECK(!drain() && consumed == 2 && !check_pair(0) && !wb[0] && !wb[1]);

	/* Both writebacks are ready. A decoder that selects the wrong instance
	 * or processes every fence would retire the peer too early. */
	wb[0] = wb[1] = cpu_to_le32(1);
	/* With no new vector, an enabled IH still returns IRQ_HANDLED and
	 * publishes the unchanged pointer. Neither fence may signal. */
	expect_empty = true;
	CHECK(!drain() && !expect_empty && !check_pair(0));
	CHECK(queued == 2 && consumed == 2 && head == 64 && acknowledgements == 1 && writes == 2);
	enqueue(CLIENT, TRAP_ID-1, 0);
	CHECK(!drain() && !check_pair(0));
	enqueue(CLIENT, TRAP_ID, 0x11);
	CHECK(!drain() && !check_pair(0));
	enqueue(CLIENT, TRAP_ID, first << 4);
	CHECK(!drain() && consumed == 6 && !check_pair(3));
	/* Both duplicate events are in the same batch. */
	enqueue(CLIENT, TRAP_ID, 0);
	enqueue(CLIENT, TRAP_ID, 0x10);
	CHECK(!drain() && !check_pair(3));
	CHECK(!errors && wraps == 2 && consumed == 8 && !head && !tail && acknowledgements == 6 && writes == 7);
	ih->enabled = false;
	for (unsigned i = 0; i < 2; ++i) dma_fence_put(pending[i]);
	amdgpu_fence_driver_sw_fini(&card);
	amdgpu_irq_fini_sw(&card);
	CHECK(!errors && !card.irq.client[CLIENT].sources);
	printf("IH6: SDMA%u first, two ready writebacks, eight vectors, two wraps, seven RAM publications\n", first);
	return 0;
}
