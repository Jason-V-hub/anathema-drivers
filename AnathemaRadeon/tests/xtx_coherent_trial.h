/* SPDX-License-Identifier: MIT */
/* Host discovery test, wrapping xb_pages_alloc, xb_pages_free and xb_vtophys. */
#include <linux/dma-mapping.h>
#include "../xb/xb.h"

u_long xkpi_pages_live(void);
int discovery_coherent_trial(void);
extern __typeof__(xb_pages_alloc) __real_xb_pages_alloc, __wrap_xb_pages_alloc;
extern __typeof__(xb_pages_free) __real_xb_pages_free, __wrap_xb_pages_free;
extern __typeof__(xb_vtophys) __real_xb_vtophys, __wrap_xb_vtophys;

struct xco_case {
	const char *name;
	size_t size;
	int fail_at;		/* page that must cause rejection, or -1 for success */
	uint64_t phys[3];
};

static struct device xco_dev;
static __thread struct xco_trace {
	const struct xco_case *test;
	uintptr_t base;
	size_t size;
	void *handle;
	unsigned seen, allocs, frees, unexpected;
} *xco_active;

void *
__wrap_xb_pages_alloc(size_t size, int contig, uint64_t max_phys, void **handle)
{
	struct xco_trace *tr = xco_active;
	void *base;

	if (tr != NULL && tr->allocs++ != 0)
		return (NULL);
	base = __real_xb_pages_alloc(size, contig, max_phys, handle);
	if (tr != NULL && base != NULL) {
		tr->base = (uintptr_t)base;
		tr->size = size;
		tr->handle = *handle;
	}
	return (base);
}

void
__wrap_xb_pages_free(void *handle)
{
	struct xco_trace *tr = xco_active;

	if (tr != NULL) {
		if (tr->frees || handle == NULL || handle != tr->handle) {
			tr->unexpected++;
			return;
		}
		tr->frees++;
	}
	__real_xb_pages_free(handle);
}

uint64_t
__wrap_xb_vtophys(const void *va)
{
	struct xco_trace *tr = xco_active;
	uintptr_t off, i;

	if (tr == NULL)
		return (__real_xb_vtophys(va));
	off = (uintptr_t)va - tr->base;
	i = off / PAGE_SIZE;
	if (tr->frees || off >= tr->size || off >= tr->test->size ||
	    off % PAGE_SIZE != 0 || (uintptr_t)va % PAGE_SIZE != 0 ||
	    i >= ARRAY_SIZE(tr->test->phys)) {
		tr->unexpected++;
		return (0);
	}
	tr->seen |= 1U << i;
	return (tr->test->phys[i]);
}

#define XCO_CHECK(expr) do { \
	if (!(expr)) { \
		printf("xtx coherent %s mask=%#jx size=%zu: %s\n", \
		    t->name, (uintmax_t)mask, t->size, #expr); \
		bad = 1; \
	} \
} while (0)

static int
xco_attempt(const struct xco_case *t, uint64_t mask, u_long baseline)
{
	const dma_addr_t sentinel = 0x5a5aa5a5a5a55a5aULL;
	struct xco_trace tr = { .test = t };
	unsigned pages = (t->size + PAGE_SIZE - 1) / PAGE_SIZE;
	dma_addr_t handle = sentinel;
	void *buf;
	int bad = 0;

	xco_active = &tr;
	buf = linux_dma_alloc_coherent(&xco_dev, t->size, &handle, GFP_KERNEL);
	xco_active = NULL;
	if (t->fail_at >= 0) {
		XCO_CHECK(tr.frees == 1);
		XCO_CHECK(tr.seen & (1U << t->fail_at));
		XCO_CHECK(buf == NULL);
		XCO_CHECK(handle == sentinel);
		XCO_CHECK(xkpi_pages_live() == baseline);
	} else {
		XCO_CHECK(tr.frees == 0);
		XCO_CHECK(buf != NULL && (uintptr_t)buf == tr.base);
		XCO_CHECK(handle == t->phys[0]);
		XCO_CHECK(tr.seen == (1U << pages) - 1);
		XCO_CHECK(xkpi_pages_live() == baseline + pages);
	}
	/* Also release an unexpected success before trying the next case. */
	if (buf != NULL) {
		tr.size = 0;	/* No lookups during teardown. */
		xco_active = &tr;
		dma_free_coherent(&xco_dev, t->size, buf, handle);
		xco_active = NULL;
	}
	XCO_CHECK(tr.allocs == 1 && tr.frees == 1);
	XCO_CHECK(tr.unexpected == 0);
	XCO_CHECK(xkpi_pages_live() == baseline);
	return (bad);
}
#undef XCO_CHECK

int
discovery_coherent_trial(void)
{
	const uint64_t masks[] = { DMA_BIT_MASK(32), DMA_BIT_MASK(64) };
	const uint64_t a = 0x12000000, b = a + PAGE_SIZE, c = b + PAGE_SIZE;
	struct xco_case retry = { "clean retry", 0, -1, { a, b, c } };
	u_long baseline = xkpi_pages_live();
	int bad = 0;

	for (unsigned m = 0; m < ARRAY_SIZE(masks); m++) {
		const uint64_t last = masks[m] - (PAGE_SIZE - 1);
		const struct xco_case cases[] = {
			{ "unaligned base", PAGE_SIZE, 0, { a + 1 } },
			{ "missing base", PAGE_SIZE, 0, { 0 } },
			{ "mapping error", 1, 0, { DMA_MAPPING_ERROR } },
			{ "unaligned second", PAGE_SIZE + 1, 1, { a, b + 1 } },
			{ "skipped page", PAGE_SIZE + 1, 1, { a, c } },
			/* Valid endpoints alone cannot establish contiguity. */
			{ "missing middle", 3 * PAGE_SIZE, 1, { a, 0, c } },
			{ "gap in middle", 3 * PAGE_SIZE, 1, { a, c + PAGE_SIZE, c } },
			{ "missing tail", 2 * PAGE_SIZE + 1, 2, { a, b, 0 } },
			{ "repeated tail", 2 * PAGE_SIZE + 1, 2, { a, b, b } },
			{ "past mask", PAGE_SIZE + 1, 0, { last, last + PAGE_SIZE } },
			{ "last page", PAGE_SIZE, -1, { last } },
			{ "last two pages", 2 * PAGE_SIZE, -1, { last - PAGE_SIZE, last } },
		};

		if (linux_dma_tag_init_coherent(&xco_dev, masks[m]) != 0)
			return (1);
		for (unsigned i = 0; i < ARRAY_SIZE(cases); i++) {
			bad |= xco_attempt(&cases[i], masks[m], baseline);
			if (cases[i].fail_at >= 0) {
				retry.size = cases[i].size;
				bad |= xco_attempt(&retry, masks[m], baseline);
			}
		}
	}
	return (bad);
}
