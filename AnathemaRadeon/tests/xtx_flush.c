/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
struct work_struct { int unused; };
struct dma_fence { int error, released, signaled; };
struct flush {
    struct work_struct work;
    struct dma_fence base, *update;
    void *adev;
    unsigned pasid;
};
#define container_of(p,t,m) ((t *)((char *)(p) - offsetof(t,m)))
static struct flush job;
static int flushed, expected;
static void flush_now(void *dev, unsigned id) {
    assert(dev == &job && id == 17 && !flushed && !job.base.signaled);
    flushed = 1;
}
static void dma_fence_put(struct dma_fence *f) {
    assert(f->signaled && !f->released);
    f->released = 1;
    f->error = -999;
}
static void dma_fence_set_error(struct dma_fence *f, int e) {
    assert(f == &job.base && !f->signaled && e < 0);
    f->error = e;
}
static void dma_fence_signal(struct dma_fence *f) {
    assert(f == &job.base && !f->signaled && flushed && f->error == expected);
    f->signaled = 1;
}
static void
#include "flush.inc"
int main(void) {
    const int errors[] = {0, -EIO, -ETIMEDOUT, -ECANCELED};
    for (unsigned i = 0; i < sizeof errors / sizeof *errors; ++i) {
        expected = errors[i];
        flushed = 0;
        struct dma_fence update = {.signaled = 1, .error = expected};
        job = (struct flush){.adev = &job, .pasid = 17, .update = &update};
        flush_work_fn(&job.work);
        assert(job.base.released && update.released);
    }
    puts("SDMA update status survived TLB flush in all four cases");
}
