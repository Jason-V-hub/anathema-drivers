/*
 * pagescheck.c: the system memory of src/nvos/nv.c (build.sh runs it) over a made-up kernel in which, after a while, no two pages lie side by
 * side: the card is stopped before a sleep, started after it, and RM asks for its buffers as it does in kgspCreateRadix3.
 * SPDX-License-Identifier: MIT
 */
#include "../src/nvos/nv.c"
int printf(const char *, ...);
void *calloc(unsigned long, unsigned long);
void free(void *);

static int fails;
static const char *now = "";
#define CHECK(c) do { if (!(c)) { printf("pagescheck: FAILED %s (line %d, %s)\n", #c, __LINE__, now); fails++; } } while (0)

/* ---- the kernel ---- */
struct mk_dma { NvU64 pages; int contig; NvU64 first; NvU8 *va; };
static NvU64 taken, next_page = 0x100000;       /* pages */
static int fragmented, empty, searches, aliases, dmas;
static mk_dma *dma(NvU64 size, int contig, NvU64 align)
{
    mk_dma *d;
    if (contig && size > 4096) { searches++; if (fragmented) return NULL; }
    if (empty) return NULL;
    d = calloc(1, sizeof(*d));
    d->pages = size / 4096; d->contig = contig; d->va = calloc(1, size);
    next_page = (next_page + align / 4096 - 1) & ~(align / 4096 - 1);
    d->first = next_page; next_page += 2 * d->pages + 1;
    taken += d->pages; dmas++;
    return d;
}
mk_dma *mk_dma_alloc(uint64_t size, int contig, int cache, unsigned bits) { return dma(size, contig, 4096); }
mk_dma *mk_dma_alloc_aligned(uint64_t size, uint64_t align, int cache, unsigned bits) { return dma(size, 1, align); }
void mk_dma_free(mk_dma *d) { taken -= d->pages; dmas--; free(d->va); free(d); }
void *mk_dma_va(mk_dma *d) { return d->va; }
uint64_t mk_dma_page(mk_dma *d, uint64_t i) { CHECK(i < d->pages); return (d->first + (d->contig ? i : 2 * i)) * 4096; }
void *mk_map_pages(const uint64_t *phys, uint64_t n, int cache) { aliases += (int)n; return calloc(n, 4096); }
void mk_unmap(void *va) { free(va); }
void *mk_alloc(size_t n) { return calloc(1, n); }
void mk_free(void *p, size_t n) { free(p); }
void *mk_memset(void *d, int c, size_t n) { return __builtin_memset(d, c, n); }
static int locked;
mk_mutex *mk_mutex_alloc(void) { return (mk_mutex *)&locked; }
void mk_mutex_lock(mk_mutex *m) { CHECK(!locked); locked = 1; }
void mk_mutex_unlock(mk_mutex *m) { CHECK(locked); locked = 0; }
void mk_log(const char *f, ...) {}
void mk_trace(const char *f, ...) {}
void mk_trace_error(const char *f, ...) {}
nvc_dev *nvc_the_dev;

/* ---- RM ---- */
enum { HUGE = 2 << 20 };
typedef struct { NvU32 pages, cache; NvU64 page_size; int contig, whole; void *priv, *va, *map; NvU64 *pte; } buf;
/* what the card needs at a start: count, asked with 2 MB pages and single ones after NV_ERR_NO_MEMORY, or as one piece */
static const buf wanted[] = {
    { 4458, NV_MEMORY_CACHED, HUGE, 0, 1 }, { 13733, NV_MEMORY_CACHED, HUGE, 0, 1 }, { 130, NV_MEMORY_CACHED, HUGE, 0, 1 },
    { 16, NV_MEMORY_CACHED, 4096, 1, 1 }, { 64, NV_MEMORY_UNCACHED, 4096, 1, 1 }, { 1, NV_MEMORY_CACHED, 4096, 1, 1 }, { 64, NV_MEMORY_CACHED, 4096, 0, 1 },
};
enum { N = sizeof(wanted) / sizeof(wanted[0]) };
static buf has[N];

static void give_back(buf *b)
{
    if (b->va) nv_free_kernel_mapping(NULL, b->priv, b->va, b->map);
    if (b->priv) nv_free_pages(NULL, b->pages, b->contig, b->cache, b->priv);
    free(b->pte);
    __builtin_memset(b, 0, sizeof(*b));
}

static int get(buf *b, const buf *w)
{
    NvU64 i;
    NV_STATUS st;
    *b = *w;
    b->pte = calloc(b->pages, sizeof(NvU64));
    st = nv_alloc_pages(NULL, b->pages, b->page_size, b->contig, b->cache, NV_TRUE, NV_FALSE, -1, b->pte, &b->priv);
    if (st == NV_ERR_NO_MEMORY && b->page_size > 4096) {
        b->page_size = 4096;
        st = nv_alloc_pages(NULL, b->pages, 4096, b->contig, b->cache, NV_TRUE, NV_FALSE, -1, b->pte, &b->priv);
    }
    if (st != NV_OK) { b->priv = NULL; return 0; }
    b->va = nv_alloc_kernel_mapping(NULL, b->priv, 0, 0, (NvU64)b->pages * 4096, &b->map);
    if (!b->va) return 0;
    for (i = 0; i < (NvU64)b->pages * 512; i++) if (((NvU64 *)b->va)[i]) { CHECK(!"memory of before"); break; }
    for (i = 0; i < (b->contig ? 1 : b->pages); i++) CHECK(b->pte[i] && !(b->pte[i] & 4095));
    if (b->page_size > 4096)        /* one piece inside every 2 MB */
        for (i = 1; i < b->pages; i++) if (i % 512 && b->pte[i] != b->pte[i - 1] + 4096) { CHECK(!"a hole in a large page"); break; }
    __builtin_memset(b->va, 0xa5, (NvU64)b->pages * 4096);
    return 1;
}
static void stop(void) { int i; for (i = N - 1; i >= 0; i--) give_back(&has[i]); }
static int start(void) { int i; for (i = 0; i < N; i++) if (!get(&has[i], &wanted[i])) { stop(); return 0; } return 1; }
static void fresh(void) { stop(); nvc_pages_keep(0); CHECK(!taken && !dmas); fragmented = empty = searches = aliases = 0; }

int main(void)
{
    NvU64 full;
    int i;

    now = "boot";
    CHECK(start() && !aliases); full = taken;
    stop(); CHECK(!taken);
    now = "boot, nothing large in one piece";       /* the two large ones only */
    fragmented = 1;
    CHECK(get(&has[0], &wanted[0]) && get(&has[1], &wanted[1]) && !aliases && has[1].page_size == 4096);
    fresh();

    now = "sleeps";
    CHECK(start());
    for (i = 0; i < 5; i++) {
        nvc_pages_keep(1); stop(); CHECK(taken <= full && taken + 1 >= full);
        fragmented = 1; searches = 0;
        CHECK(start() && !searches && !aliases && taken == full);
        nvc_pages_keep(0); CHECK(taken == full);
    }
    fresh();

    now = "started with single pages, then sleeps";
    fragmented = 1;
    CHECK(get(&has[0], &wanted[0]));
    nvc_pages_keep(1); give_back(&has[0]); searches = 0;
    CHECK(get(&has[0], &wanted[0]) && !searches && taken == wanted[0].pages);
    fresh();

    now = "failed starts after a wake";
    CHECK(start()); nvc_pages_keep(1); stop(); fragmented = empty = 1;
    for (i = 0; i < 20; i++) { CHECK(!start()); CHECK(taken + 1 >= full && taken <= full); }        /* the single page is missing */
    empty = 0; CHECK(start() && taken == full); nvc_pages_keep(0); CHECK(taken == full);
    fresh();

    now = "not asked for again";
    CHECK(start()); nvc_pages_keep(1); stop(); CHECK(taken); nvc_pages_keep(0); CHECK(!taken);
    CHECK(start()); nvc_pages_keep(1); stop(); nvc_pages_keep(1); CHECK(start()); nvc_pages_keep(0); CHECK(taken == full); stop(); CHECK(!taken);
    now = "never the wrong one";
    { buf a, b; fresh(); CHECK(get(&a, &wanted[4])); nvc_pages_keep(1); give_back(&a); CHECK(get(&b, &(buf){ 64, NV_MEMORY_CACHED, 4096, 1, 1 }));
      CHECK(taken == 128); give_back(&b); nvc_pages_keep(0); CHECK(!taken); }
    { buf a; const buf apart = { 64, NV_MEMORY_CACHED, 4096, 0, 1 }, whole = { 64, NV_MEMORY_CACHED, 4096, 1, 1 }; fresh(); CHECK(get(&a, &apart)); nvc_pages_keep(1); give_back(&a);
      fragmented = 1; CHECK(!get(&a, &whole)); give_back(&a); fragmented = 0; CHECK(get(&a, &whole) && ((nvc_alloc *)a.priv)->chunks[0]->contig); give_back(&a); nvc_pages_keep(0); CHECK(!taken); }

    if (fails) return 1;
    printf("pagescheck: all ok\n");
    return 0;
}
