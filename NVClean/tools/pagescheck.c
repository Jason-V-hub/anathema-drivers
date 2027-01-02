/*
 * pagescheck.c: the system memory of src/nvos/nv.c (build.sh runs it) over a made-up kernel in which, after a while, no two pages lie side by
 * side: the card is stopped before a sleep, started after it, and RM asks for its buffers as it does in kgspCreateRadix3. It gives the largest
 * one (pExternalBindata) back itself as soon as the card has started, so that one is never there to be kept; pageswake.cpp is the wake around it.
 * SPDX-License-Identifier: MIT
 */
#include "../src/nvos/nv.c"
int printf(const char *, ...);
int vsnprintf(char *, unsigned long, const char *, __builtin_va_list);
char *strstr(const char *, const char *);
void *calloc(unsigned long, unsigned long);
void free(void *);

static int fails;
static const char *now = "";
#define CHECK(c) do { if (!(c)) { printf("pagescheck: FAILED %s (line %d, %s)\n", #c, __LINE__, now); fails++; } } while (0)

/* ---- the kernel ---- */
struct mk_dma { NvU64 pages; int contig; NvU64 first; NvU8 *va; struct mk_dma *next; };
static mk_dma *all_dma;
static NvU64 taken, most, next_page = 0x100000;       /* pages */
static NvU64 room = ~0ull;                      /* pages free for single ones */
static int fewer, no_range;       /* so many large pieces and then none; no 54 MB of single pages, once */
static int fragmented, empty, searches, aliases, dmas, refused;
static NvU64 largest;                           /* fragmented: pages in the largest piece that can still be had, 0: none */
static NvU64 clock;                             /* ns */
static int search_ms = 300;                     /* what a search in vain costs */
static mk_dma *dma(NvU64 size, int contig, NvU64 align)
{
    mk_dma *d;
    if (contig && size > 4096) { searches++; if (fragmented && size / 4096 > largest) { clock += search_ms * 1000000ull; return NULL; } }
    if (contig && fewer && size / 4096 == largest && !--fewer) largest /= 2;
    if (!contig && no_range && size / 4096 == 13733) { no_range = 0; refused++; return NULL; }
    if (empty || size / 4096 > room) { refused++; return NULL; }
    if (room != ~0ull && contig && size > 4096) room -= size / 4096;
    d = calloc(1, sizeof(*d));
    d->pages = size / 4096; d->contig = contig; d->va = calloc(1, size);
    next_page = (next_page + align / 4096 - 1) & ~(align / 4096 - 1);
    d->first = next_page; next_page += 2 * d->pages + 1;
    taken += d->pages; dmas++; if (taken > most) most = taken;
    d->next = all_dma; all_dma = d;
    return d;
}
mk_dma *mk_dma_alloc(uint64_t size, int contig, int cache, unsigned bits) { return dma(size, contig, 4096); }
mk_dma *mk_dma_alloc_aligned(uint64_t size, uint64_t align, int cache, unsigned bits) { return dma(size, 1, align); }
void mk_dma_free(mk_dma *d) { mk_dma **p = &all_dma; while (*p != d) p = &(*p)->next; *p = d->next; taken -= d->pages; dmas--; free(d->va); free(d); }
void *mk_dma_va(mk_dma *d) { return d->va; }
/* what the card reads at a device address: the memory that lies there, whatever mapping the processor wrote through */
static const NvU32 *card_reads(NvU64 at)
{
    const mk_dma *d;
    for (d = all_dma; d; d = d->next) {
        const NvU64 o = at / 4096 - d->first;
        if (at / 4096 >= d->first && o < (d->contig ? d->pages : 2 * d->pages) && (d->contig || !(o & 1))) return (const NvU32 *)(d->va + (d->contig ? o : o / 2) * 4096);
    }
    return NULL;
}
uint64_t mk_dma_page(mk_dma *d, uint64_t i) { CHECK(i < d->pages); return (d->first + (d->contig ? i : 2 * i)) * 4096; }
void *mk_map_pages(const uint64_t *phys, uint64_t n, int cache) { aliases += (int)n; return calloc(n, 4096); }
void mk_unmap(void *va) { free(va); }
static int small;       /* nv.c's own notes of its buffers */
void *mk_alloc(size_t n) { small++; return calloc(1, n); }
void mk_free(void *p, size_t n) { if (p) small--; free(p); }
void *mk_memset(void *d, int c, size_t n) { return __builtin_memset(d, c, n); }
void *mk_memcpy(void *d, const void *s, size_t n) { return __builtin_memcpy(d, s, n); }
static int locked;
mk_mutex *mk_mutex_alloc(void) { return (mk_mutex *)&locked; }
void mk_mutex_lock(mk_mutex *m) { CHECK(!locked); locked = 1; }
void mk_mutex_unlock(mk_mutex *m) { CHECK(locked); locked = 0; }
static char said[4096];  /* since the test emptied it */
void mk_log(const char *f, ...)
{
    const unsigned long n = __builtin_strlen(said);
    __builtin_va_list a; __builtin_va_start(a, f); vsnprintf(said + n, sizeof(said) - n, f, a); __builtin_va_end(a);
}
uint64_t mk_now_ns(void) { return clock; }
static int onepage;     /* nvc_onepage */
uint64_t mk_boot_arg(const char *name, uint64_t def) { return onepage && strstr(name, "nvc_onepage") ? (uint64_t)onepage : def; }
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
enum { BINDATA = 1 };
static NvU32 written;         /* different at every start: what a sleep left behind is not taken for it */
static int fell[N], late;     /* asked again with single pages; late: starts that fail after all memory was there */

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
        if (w >= wanted && w < wanted + N) fell[w - wanted]++;
        st = nv_alloc_pages(NULL, b->pages, 4096, b->contig, b->cache, NV_TRUE, NV_FALSE, -1, b->pte, &b->priv);
    }
    if (st != NV_OK) { b->priv = NULL; return 0; }
    b->va = nv_alloc_kernel_mapping(NULL, b->priv, 0, 0, (NvU64)b->pages * 4096, &b->map);
    if (!b->va) return 0;
    for (i = 0; i < (NvU64)b->pages * 512; i++) if (((NvU64 *)b->va)[i]) { CHECK(!"memory of before"); break; }
    for (i = 0; i < (b->contig ? 1 : b->pages); i++) CHECK(b->pte[i] && !(b->pte[i] & 4095));
    if (b->page_size > 4096)        /* one piece inside every 2 MB */
        for (i = 1; i < b->pages; i++) if (i % 512 && b->pte[i] != b->pte[i - 1] + 4096) { CHECK(!"a hole in a large page"); break; }
    for (i = 0; i < (NvU64)b->pages * 1024; i++) ((NvU32 *)b->va)[i] = (NvU32)i * 2654435761u + written;
    if (b->page_size == HUGE || w->page_size == HUGE) {     /* kgspCreateRadix3: written once, and the mapping goes before the card reads it */
        nv_free_kernel_mapping(NULL, b->priv, b->va, b->map); b->va = b->map = NULL;
        for (i = 0; i < (NvU64)b->pages * 1024; i++) { const NvU32 *c = card_reads(b->pte[i / 1024]); if (!c || c[i % 1024] != (NvU32)i * 2654435761u + written) { CHECK(!"the card reads something else"); break; } }
    }
    written++;
    return 1;
}
static void stop(void) { int i; for (i = N - 1; i >= 0; i--) give_back(&has[i]); }
static int start(void)
{
    int i;
    for (i = 0; i < N; i++) if (!get(&has[i], &wanted[i])) { stop(); return 0; }
    if (late) { late--; stop(); return 0; }
    give_back(&has[BINDATA]);
    return 1;
}
static void fresh(void) { stop(); nvc_pages_keep(0); CHECK(!taken && !dmas && !small); fragmented = empty = searches = aliases = refused = late = 0; largest = most = 0; __builtin_memset(&gone, 0, sizeof(gone)); room = ~0ull; __builtin_memset(fell, 0, sizeof(fell)); }
/* only the largest one had to be asked for again, n times */
static int fell_back(int n) { int i; for (i = 0; i < N; i++) if (fell[i] != (i == BINDATA ? n : 0)) return 0; return 1; }

/* ---- the wake (pageswake.cpp) ---- */
int pc_start(void) { return start(); }
void pc_stop(void) { stop(); }
void pc_bad(const char *what) { printf("pagescheck: FAILED %s (pageswake.cpp, %s)\n", what, now); fails++; }
int pc_wake(void (*pause)(unsigned tried), unsigned *ms, int *starts); int pc_part(char what); void pc_anew(void);
static NvU64 before;
static void still(unsigned tried) { CHECK(taken + 1 >= before && taken <= before); }      /* a failed start leaves nothing and loses nothing */
static void third(unsigned tried) { still(tried); if (tried == 2) room = ~0ull; }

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
        fragmented = 1; nvc_pages_keep(1); stop(); CHECK(taken <= full && taken + 1 >= full);
        searches = 0; __builtin_memset(fell, 0, sizeof(fell));
        said[0] = 0;
        CHECK(start() && fell_back(1) && !searches && !aliases);        /* the largest one in single pages at once */
        CHECK(strstr(said, "13733 pages: at a wake without a search, RM asks for single pages"));
        said[0] = 0; nvc_pages_keep(0); CHECK(taken == full && strstr(said, "given back: 13733 pages that only this start needed, 0 pages kept"));
    }
    fresh();

    now = "the firmware's buffer laid ready before the sleep";
    CHECK(start()); fragmented = 1; largest = 512;
    for (i = 0; i < 4; i++) {
        said[0] = 0; nvc_pages_keep(1); CHECK(taken == full + 13733 && strstr(said, "13733 pages laid ready for the wake in 27 pieces"));
        nvc_pages_keep(1); CHECK(taken == full + 13733);            /* asked twice: one is enough */
        stop(); largest = 0; searches = refused = 0; said[0] = 0; most = 0; __builtin_memset(fell, 0, sizeof(fell));
        CHECK(start() && fell_back(1) && !searches && !aliases && strstr(said, "13733 pages for the firmware in 27 pieces"));
        CHECK(most == full - 1 + 2 * 13733);                           /* the range RM writes into is there only until it has written */
        CHECK(taken == full + 13733); nvc_pages_keep(0); CHECK(taken == full && strstr(said, "given back: 13733 pages that only this start needed, 0 pages kept"));
        largest = 512;
    }
    search_ms = 10;
    now = "another buffer, smaller, was given back since";
    { buf b; CHECK(get(&b, &(buf){ 2000, NV_MEMORY_CACHED, 4096, 0, 1 })); give_back(&b); }
    said[0] = 0; nvc_pages_keep(1); CHECK(strstr(said, "13733 pages laid ready for the wake in 27 pieces")); stop(); CHECK(start()); nvc_pages_keep(0); CHECK(taken == full);
    now = "smaller pieces before the sleep";
    largest = 64; said[0] = 0; nvc_pages_keep(1); CHECK(strstr(said, "laid ready for the wake in 215 pieces, 30 ms; of 2048 KB and smaller: 0 0 0 215 0 0")); stop(); largest = 0; CHECK(start()); nvc_pages_keep(0); CHECK(taken == full);
    now = "the large pieces run out on the way";
    largest = 512; fewer = 20; said[0] = 0; nvc_pages_keep(1); CHECK(strstr(said, "laid ready for the wake in 34 pieces") && strstr(said, "smaller: 20 14 0 0 0 0")); stop(); CHECK(start()); nvc_pages_keep(0); CHECK(taken == full); fewer = 0;
    now = "no time before the sleep: given up after 100 ms, and what was found is given back";
    largest = 512; fewer = 20; search_ms = 100; said[0] = 0; searches = 0; nvc_pages_keep(1); CHECK(taken == full && searches == 21 && strstr(said, "could not be laid ready") && strstr(said, "(10240 found, 100 ms, no more time)"));
    fewer = 0; search_ms = 10; stop(); said[0] = 0; CHECK(start() && strstr(said, "in 13733 pieces")); nvc_pages_keep(0); CHECK(taken == full);
    now = "no pieces before the sleep: as without";
    largest = 8; said[0] = 0; searches = 0; nvc_pages_keep(1); CHECK(taken == full && searches <= 8 && strstr(said, "13733 pages could not be laid ready")); stop(); searches = 0;
    CHECK(start() && !searches && strstr(said, "in 13733 pieces")); nvc_pages_keep(0); CHECK(taken == full);
    now = "nearly no memory before the sleep";
    largest = 512; room = 300; said[0] = 0; nvc_pages_keep(1); CHECK(taken == full && strstr(said, "could not be laid ready")); room = ~0ull; stop(); CHECK(start()); nvc_pages_keep(0); CHECK(taken == full);
    now = "no memory for the range RM writes into: the pieces are given back for single pages";
    nvc_pages_keep(1); stop(); largest = 0; no_range = 1; said[0] = 0; CHECK(start() && strstr(said, "in 13733 pieces")); CHECK(taken == full + 13733); nvc_pages_keep(0); CHECK(taken == full && !no_range);
    now = "starts that fail late with it";
    largest = 512; nvc_pages_keep(1); stop(); largest = 0; late = 3; for (i = 0; i < 3; i++) { CHECK(!start() && taken + 1 >= full + 13733 && taken <= full + 13733); }
    said[0] = 0; CHECK(start() && strstr(said, "in 27 pieces")); nvc_pages_keep(0); CHECK(taken == full);
    now = "the sleep is broken off before the card was stopped";
    largest = 512; nvc_pages_keep(1); nvc_pages_keep(0); CHECK(taken == full);
    now = "the next sleep before the wake is over";
    nvc_pages_keep(1); stop(); CHECK(start()); nvc_pages_keep(1); CHECK(taken == full + 13733); stop(); CHECK(start() && strstr(said, "in 27 pieces")); nvc_pages_keep(0); CHECK(taken == full);
    now = "let go while asleep";        /* the driver is stopped: NVCleanFB::stop */
    nvc_pages_keep(1); stop(); nvc_pages_keep(0); CHECK(!taken && !dmas && !small);
    now = "RM gives it back with its mapping still there";
    CHECK(start()); nvc_pages_keep(1); stop();
    { buf a = { 13733, NV_MEMORY_CACHED, 4096, 0, 1 }; a.pte = calloc(a.pages, sizeof(NvU64));
      CHECK(nv_alloc_pages(NULL, a.pages, 4096, 0, a.cache, NV_TRUE, NV_FALSE, -1, a.pte, &a.priv) == NV_OK);
      CHECK(!nv_alloc_kernel_mapping(NULL, a.priv, 5, 0, 40 * 4096, &a.map) && !nv_alloc_kernel_mapping(NULL, a.priv, 0, 0, 13732 * 4096, &a.map));      /* only as a whole */
      a.va = nv_alloc_kernel_mapping(NULL, a.priv, 0, 0, 13733ull * 4096, &a.map); CHECK(a.va);
      nv_free_pages(NULL, a.pages, 0, a.cache, a.priv); free(a.pte); CHECK(taken <= full + 13733); }
    CHECK(start() && strstr(said, "in 27 pieces")); nvc_pages_keep(0); CHECK(taken == full);
    now = "switched off, and every second sleep, to compare";
    onepage = 2; nvc_pages_keep(1); CHECK(taken == full); stop(); CHECK(start()); nvc_pages_keep(0); CHECK(taken == full);
    onepage = 3; { int had = 0, last = -1; for (i = 0; i < 6; i++) { int h; nvc_pages_keep(1); h = taken > full; CHECK(h != last); last = h; had += h; stop(); CHECK(start()); nvc_pages_keep(0); CHECK(taken == full); } CHECK(had == 3); } onepage = 0;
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
    empty = 0; CHECK(start()); nvc_pages_keep(0); CHECK(taken == full);
    fresh();

    now = "a start fails late: the next one has the largest one too";
    CHECK(start()); fragmented = 1; nvc_pages_keep(1); stop(); late = 1; CHECK(!start()); searches = 0; room = 0;
    { const int n = refused; CHECK(taken + 1 >= full + wanted[BINDATA].pages); room = 1; CHECK(start() && !searches && refused == n); }
    nvc_pages_keep(0); CHECK(taken == full);
    fresh();

    { unsigned ms; int n;
      now = "wakes with single pages";
      CHECK(start()); fragmented = 1;
      for (i = 0; i < 5; i++) { __builtin_memset(fell, 0, sizeof(fell)); CHECK(pc_wake(NULL, &ms, &n) && n == 1 && !ms && fell_back(1) && taken == full && !aliases); }
      now = "a wake without single pages, free again after a while";
      before = full; room = wanted[BINDATA].pages - 1; refused = 0;
      CHECK(pc_wake(third, &ms, &n) && n > 2 && refused == n - 1 && taken == full);
      now = "a wake without single pages: given up";
      room = wanted[BINDATA].pages - 1; refused = 0;
      CHECK(!pc_wake(still, &ms, &n) && refused == n && n == 22 && ms > 300000 && ms < 600000); still(0);
      printf("pagescheck: no single pages: given up after %d starts in %u s, %llu of %llu pages still kept for the next wake\n", n, ms / 1000, (unsigned long long)taken, (unsigned long long)full);
      now = "the wake after that"; room = ~0ull;
      CHECK(pc_wake(still, &ms, &n) && n == 1 && taken == full);
    }
    fresh();

    search_ms = 10;
    now = "what was laid aside comes back, however the sleep ends";
#define BACK CHECK(taken == full && laid == returned && laid > was)
    { NvU32 was = 0; int i2;
      fresh(); pc_anew(); CHECK(start()); full = taken; fragmented = 1; largest = 512; laid = returned = 0; said[0] = 0;
      CHECK(pc_part('d') && taken > 13733 && laid == 27 && !returned); CHECK(pc_part('u')); BACK; CHECK(strstr(said, "laid ready for wakes: 27 taken, 27 given back"));      /* an ordinary one */
      was = laid; CHECK(pc_part('d') && !pc_part('d') && laid == was + 27); CHECK(pc_part('u')); BACK;      /* asked to sleep twice */
      for (i2 = 0; i2 < 4; i2++) { was = laid; CHECK(pc_part('d')); CHECK(pc_part('u')); BACK; }            /* one after the other */
      was = laid; nvc_pages_keep(1); CHECK(laid == was + 27); nvc_pages_keep(0); BACK;                      /* broken off before the card was stopped */
      was = laid; CHECK(pc_part('d')); late = 1; CHECK(pc_part('u') && !late); BACK;                        /* the first of the wake's two tries fails */
      was = laid; CHECK(pc_part('d')); late = 2; CHECK(!pc_part('u') && !pc_part('d') && pc_part('u')); BACK;       /* the wake fails; the next sleep finds the card stopped, and its wake lights it */
      was = laid; CHECK(pc_part('d')); pc_part('e'); CHECK(!taken && laid == returned && laid == was + 27);  /* the driver is stopped while asleep */
      CHECK(!pc_part('u') && !pc_part('d') && !taken && laid == was + 27);                                    /* a wake and a sleep after that */
      pc_anew(); CHECK(start()); was = laid; CHECK(pc_part('d')); late = 2; CHECK(!pc_part('u') && taken); pc_part('e'); CHECK(!taken && laid == returned && laid > was);      /* and after a failed wake */
      pc_anew(); CHECK(start()); was = laid; CHECK(pc_part('d')); late = 1; CHECK(!pc_part('l') && !taken && laid == returned && laid > was);      /* lost for good */
      pc_anew(); fresh(); }
    search_ms = 300;
    now = "the first start searches, and so does one after the card was lit again";
    fragmented = 1; __builtin_memset(fell, 0, sizeof(fell)); CHECK(get(&has[1], &wanted[1]) && searches == 2 && fell[1] == 1); fresh();
    CHECK(get(&has[1], &wanted[1]) && searches == 1 && !fell[1] && has[1].page_size == HUGE); fresh();
    CHECK(start()); nvc_pages_keep(1); stop(); CHECK(start()); nvc_pages_keep(0); stop(); searches = 0; CHECK(get(&has[1], &wanted[1]) && searches == 1); fresh();
    now = "a wake with memory in one piece";        /* single pages all the same: nothing is tried first */
    CHECK(start()); nvc_pages_keep(1); stop(); searches = 0; CHECK(start() && !searches && fell_back(1)); nvc_pages_keep(0); CHECK(taken == full);
    fresh();

    now = "in how many pieces";
    said[0] = 0; CHECK(start() && strstr(said, "4458 pages for the firmware in 1 pieces") && strstr(said, "13733 pages for the firmware in 1 pieces") && !strstr(said, " 130 pages"));
    fragmented = 1; nvc_pages_keep(1); stop(); said[0] = 0; CHECK(start() && strstr(said, "4458 pages for the firmware in 1 pieces") && strstr(said, "13733 pages for the firmware in 13733 pieces"));
    fresh();
    now = "single pages at the first start, when asked to";
    onepage = 1; said[0] = 0;
    CHECK(start() && fell_back(1) && !aliases && strstr(said, "4458 pages for the firmware in 1 pieces") && strstr(said, "13733 pages: nvc_onepage=1") && !strstr(said, "at a wake"));
    full = taken; nvc_pages_keep(1); stop(); said[0] = 0; CHECK(start() && strstr(said, "13733 pages: at a wake") && !strstr(said, "nvc_onepage")); nvc_pages_keep(0); CHECK(taken == full);
    onepage = 0; fresh();

    now = "where the time goes";
    fragmented = 1; said[0] = 0; nvc_times_begin();
    nvc_times_wait(clock, 5000);                                    /* before the large buffers: not the firmware's */
    clock += 200 * 1000000ull; CHECK(get(&has[1], &wanted[1]));
    clock += 90 * 1000000ull;
    for (i = 0; i < 80; i++) { const NvU64 t = clock; clock += 1000000; nvc_times_wait(t, 5000); if (i < 79) clock += 9000000; }
    for (i = 0; i < 3; i++) { nvc_times_config(0x9c); clock += 1000000; }
    clock += 50 * 1000000ull;
    for (i = 0; i < 1300; i++) { const NvU64 t = clock; nvc_times_config(0xb8); clock += i == 7 ? 21000000 : 1000000; nvc_times_wait(t, 1000000); }
    { const NvU64 t = clock; nvc_times_wait(t, 5000); }             /* after the first long wait: not the firmware's either */
    nvc_times_config(0xc4); nvc_times_end();
    CHECK(strstr(said, "start times: 3054 ms: 200 before the large buffers, 600 for their memory (2 requests), 791 until the firmware runs (80 waits, 80 ms inside them), "
                       "1319 reading config 0xb8 (1300 times), 144 other"));
    CHECK(strstr(said, "waits of 1300 ms took 1320 ms, one of them 20 ms too long"));
    said[0] = 0; nvc_times_wait(clock, 1000000); nvc_times_config(0xb8); nvc_times_end(); CHECK(!said[0]);      /* between two starts nothing is counted */
    nvc_times_begin(); clock += 7000000; nvc_times_end(); CHECK(strstr(said, "start times: 7 ms: 0 before the large buffers, 0 for their memory (0 requests), 0 until") && strstr(said, "7 other"));
    fresh();

    now = "not asked for again";
    CHECK(start()); nvc_pages_keep(1); stop(); CHECK(taken); said[0] = 0; nvc_pages_keep(0); CHECK(!taken && strstr(said, "given back: 0 pages that only this start needed, ") && !strstr(said, " 0 pages kept"));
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
