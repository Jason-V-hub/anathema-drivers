/* SPDX-License-Identifier: MIT */
/* Host tests only. Metadata is synthetic. In local mode, payload bytes
 * come from an explicit directory and are verified by the real digest. */
#pragma once
#include "../xb/xtx_c8_bridge.h"
#include <assert.h>
#include <stdlib.h>
static char directory;
static int ready(void *c) { (void)c; return 1; }
static uint64_t now(void *c) { (void)c; return 1; }
static void sleep_mock(void *c, uint64_t n) { (void)c; (void)n; abort(); }
static size_t indices[XTX_C8_COUNT];
static int open_mock(void *c, const char *path, int dir, void **f)
{
    (void)c;
    if (dir) { *f = &directory; return XTX_OPEN_OK; }
    assert(!strncmp(path, XTX_FILES_DIR "/", sizeof(XTX_FILES_DIR)));
    for (size_t i = 0; i < XTX_C8_COUNT; ++i)
        if (!strcmp(path + sizeof(XTX_FILES_DIR), xtx_c8_pins[i].name + 7)) {
            indices[i] = i;
            *f = &indices[i];
            return XTX_OPEN_OK;
        }
    return XTX_OPEN_MISSING;
}
static int stat_mock(void *c, void *f, struct xtx_files_stat *s)
{
    (void)c;
    memset(s, 0, sizeof(*s));
    s->kind = f == &directory ? XTX_KIND_DIR : XTX_KIND_FILE;
    s->links = 1;
    if (f != &directory) s->size = xtx_c8_pins[*(size_t *)f].size;
    return 0;
}
static void close_mock(void *c, void *f, int dir) { (void)c; assert(dir == (f == &directory)); }
static void *allocate(void *c, size_t n) { (void)c; return xb_alloc(n, 0); }
static void discard(void *c, void *p, size_t n) { (void)c; xb_free(p, n); }
static void message(void *c, const char *a, const char *b) { (void)c; (void)a; (void)b; }

#ifdef XTX_LOCAL_PINS
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../../shared/fw_file.h"
static uint8_t *local[XTX_C8_COUNT];
static size_t changed = XTX_C8_COUNT;

static int read_local(void *c, void *f, uint64_t off, void *dst, size_t n, size_t *got)
{
    (void)c;
    const size_t i = *(size_t *)f;
    assert(off <= xtx_c8_pins[i].size);
    size_t left = xtx_c8_pins[i].size - off;
    *got = n < left ? n : left;
    memcpy(dst, local[i] + off, *got);
    if (i == changed && !off && *got) ((uint8_t *)dst)[0] ^= 1;
    return 0;
}

static int digest_local(void *c, const void *p, size_t n, uint8_t out[32])
{
    (void)c;
    anx_fw_sha256(p, n, out);
    return 0;
}

static int read_pin(int dir, size_t i)
{
    const struct xtx_fw_pin *pin = &xtx_c8_pins[i];
    int fd = openat(dir, pin->name + sizeof("amdgpu/") - 1, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return -1;
    struct stat st;
    size_t done = 0;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size == (off_t)pin->size) {
        local[i] = malloc(pin->size);
        while (local[i] && done < pin->size) {
            ssize_t n = read(fd, local[i] + done, pin->size - done);
            if (n <= 0) break;
            done += (size_t)n;
        }
    }
    close(fd);
    return done == pin->size ? 0 : -1;
}

static const struct xtx_files_ops local_ops = {NULL, ready, now, sleep_mock, open_mock, stat_mock,
    read_local, close_mock, allocate, discard, digest_local, message};
#endif
