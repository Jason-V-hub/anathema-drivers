/* SPDX-License-Identifier: MIT */
/* Only the discovery executable wraps these calls. No device or I/O is involved. */
#include <drm/ttm/ttm_device.h>
#include <drm/ttm/ttm_pool.h>
#include <drm/ttm/ttm_tt.h>
#include <linux/dma-mapping.h>
#include "../lkpi/xkpi_buffer.h"

int xkpi_tt_alloc(struct ttm_pool *, struct ttm_tt *, struct ttm_operation_ctx *);
void xkpi_tt_free(struct ttm_pool *, struct ttm_tt *);
u_long xkpi_pages_live(void);
int discovery_tt_trial(void);

extern __typeof__(lkpi_dma_map_phys) __real_lkpi_dma_map_phys, __wrap_lkpi_dma_map_phys;
extern __typeof__(lkpi_dma_unmap) __real_lkpi_dma_unmap, __wrap_lkpi_dma_unmap;
extern __typeof__(xkpi_buffer_free) __real_xkpi_buffer_free, __wrap_xkpi_buffer_free;

enum { XTT_PAGES = 5, XTT_LIMIT = 16 };
static struct device xtt_dev;
/* Only this fixture uses xtt_dev. Count actual successful maps and all
 * unmaps, including any that occur outside the expected owner trace. */
static int xtt_live, xtt_stray;
static struct xtt_trace {
	struct ttm_tt *tt;
	u_long baseline;
	struct vm_page *first;
	dma_addr_t mapped[XTT_LIMIT];
	int slots, fail_at, maps, unmaps, releases, bad;
} xtt;

#define XTT_CHECK(i, expr) do { \
	if (!(expr)) { \
		printf("xtx tt fail_at=%d slot=%d: %s\n", xtt.fail_at, (i), #expr); \
		xtt.bad = 1; \
	} \
} while (0)

dma_addr_t
__wrap_lkpi_dma_map_phys(struct device *dev, vm_paddr_t phys, size_t len,
    enum dma_data_direction dir, unsigned long attrs)
{
	dma_addr_t addr;
	int i;

	if (dev == &xtt_dev && !xtt.tt) ++xtt_stray;
	if (dev != &xtt_dev || !xtt.tt)
		return (__real_lkpi_dma_map_phys(dev, phys, len, dir, attrs));
	i = xtt.maps++;
	if (i == 0) {
		xtt.first = xtt.tt->pages[0];
		XTT_CHECK(i, xkpi_pages_live() == xtt.baseline + xtt.slots);
	}
	XTT_CHECK(i, i < xtt.slots && xtt.tt->pages[i] && xtt.tt->pages[i]->phys_addr == phys);
	XTT_CHECK(i, len == PAGE_SIZE && dir == DMA_BIDIRECTIONAL && !attrs);
	if (i == xtt.fail_at && i < xtt.slots)
		return (DMA_MAPPING_ERROR);
	addr = __real_lkpi_dma_map_phys(dev, phys, len, dir, attrs);
	XTT_CHECK(i, addr == phys && addr && addr != DMA_MAPPING_ERROR);
	if (addr != DMA_MAPPING_ERROR) ++xtt_live;
	if (i < xtt.slots)
		xtt.mapped[i] = addr;
	return (addr);
}

void
__wrap_lkpi_dma_unmap(struct device *dev, dma_addr_t addr, size_t len,
    enum dma_data_direction dir, unsigned long attrs)
{
	if (dev == &xtt_dev) {
		if (!xtt.tt || xtt_live <= 0) ++xtt_stray;
		--xtt_live;
	}
	if (dev == &xtt_dev && xtt.tt) {
		int i = xtt.unmaps++;

		if (xtt.fail_at < xtt.slots) {
			i = xtt.fail_at - 1 - i;
			XTT_CHECK(i, xtt.maps == xtt.fail_at + 1);
		}
		XTT_CHECK(i, i >= 0 && i < xtt.fail_at && addr && addr == xtt.mapped[i]);
		XTT_CHECK(i, len == PAGE_SIZE && dir == DMA_BIDIRECTIONAL && !attrs);
	}
	__real_lkpi_dma_unmap(dev, addr, len, dir, attrs);
}

void
__wrap_xkpi_buffer_free(struct vm_page *first)
{
	if (!xtt.tt) {
		__real_xkpi_buffer_free(first);
		return;
	}
	if (xtt.releases || !first || first != xtt.first) {
		XTT_CHECK(0, !xtt.releases && first && first == xtt.first);
		return;
	}
	XTT_CHECK(0, xtt.unmaps == xtt.fail_at);
	/* Check the slots while the allocation is still alive. */
	if (xtt.fail_at < xtt.slots)
		for (int i = 0; i < xtt.slots; i++) {
			XTT_CHECK(i, xtt.tt->pages[i] == NULL);
			XTT_CHECK(i, xtt.tt->dma_address[i] == 0);
		}
	xtt.first = NULL;
	xtt.releases++;
	__real_xkpi_buffer_free(first);
	XTT_CHECK(0, xkpi_pages_live() == xtt.baseline);
}

/* fail_at == XTT_PAGES lets every map through on the retry. */
static int
xtt_attempt(struct ttm_pool *pool, struct ttm_tt *tt, int fail_at, u_long baseline)
{
	int i, ret;

	xtt = (struct xtt_trace){ .tt = tt, .slots = XTT_PAGES, .fail_at = fail_at, .baseline = baseline };
	ret = xkpi_tt_alloc(pool, tt, NULL);
	if (fail_at < XTT_PAGES) {
		XTT_CHECK(fail_at, ret == -EFAULT && xtt.maps == fail_at + 1);
	} else {
		XTT_CHECK(0, ret == 0 && xtt.maps == XTT_PAGES);
		XTT_CHECK(0, !xtt.unmaps && !xtt.releases && xkpi_pages_live() == baseline + XTT_PAGES);
		for (i = 0; i < XTT_PAGES; i++)
			XTT_CHECK(i, tt->pages[i] && tt->dma_address[i] == xtt.mapped[i]);
	}
	if (!ret && !xtt.releases && tt->pages[0])
		xkpi_tt_free(pool, tt);
	XTT_CHECK(0, xtt.unmaps == fail_at && xtt.releases == 1 && !xtt_live && !xtt_stray);
	XTT_CHECK(0, xkpi_pages_live() == baseline);
	xtt.tt = NULL;
	return (xtt.bad);
}
#undef XTT_CHECK

int
discovery_tt_trial(void)
{
	struct ttm_pool pool = { .dev = &xtt_dev };
	u_long baseline = xkpi_pages_live();
	int i, bad = 0;

	linux_dma_tag_init(&xtt_dev, ~0ULL);
	for (i = 0; i < XTT_PAGES; i++) {
		struct vm_page *pages[XTT_PAGES] = { NULL };
		dma_addr_t dma[XTT_PAGES];
		struct ttm_tt tt = { .pages = pages, .dma_address = dma,
		    .num_pages = XTT_PAGES, .caching = ttm_cached };

		/* A failed retry must clear even the entries it never reached. */
		for (int j = 0; j < XTT_PAGES; j++)
			dma[j] = (j + 1) * PAGE_SIZE;
		bad |= xtt_attempt(&pool, &tt, i, baseline);
		bad |= xtt_attempt(&pool, &tt, XTT_PAGES, baseline);
	}
	return (bad);
}
