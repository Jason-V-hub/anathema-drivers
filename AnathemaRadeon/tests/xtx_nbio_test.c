/* SPDX-License-Identifier: MIT */
/* Linux userspace only. The adapter replaces the soc21 object in this one
 * binary to observe its file-local allocator. The device has no mapping. */
#include "soc21.c"
#include "nbio_v4_3.h"
#include <nbio/nbio_4_3_0_offset.h>
#include <nbio/nbio_4_3_0_sh_mask.h>

int xkpi_init(int);
extern u32 xkpi_real_rreg(struct amdgpu_device *, u32, u32);
extern void xkpi_real_wreg(struct amdgpu_device *, u32, u32, u32);

#define CHECK(c) do { if (!(c)) { printf("NBIO test failed at %d: %s\n", __LINE__, #c); return 1; } } while (0)
#define ENTRY(i) _Static_assert(regS2A_DOORBELL_ENTRY_##i##_CTRL_BASE_IDX == 3 && \
	regS2A_DOORBELL_ENTRY_##i##_CTRL == 0x4f7640 + (i), "NBIO entry changed")
ENTRY(0);
ENTRY(2);
ENTRY(3);
#define SIZE_MASK S2A_DOORBELL_ENTRY_2_CTRL__S2A_DOORBELL_PORT2_RANGE_SIZE_MASK
_Static_assert(SIZE_MASK == 0x01fe0000, "range size");
_Static_assert(S2A_DOORBELL_ENTRY_2_CTRL__S2A_DOORBELL_PORT2_RANGE_OFFSET_MASK == 0x1ff80,
	       "range offset");

/* C8 NBIF 4.3.0 segment bases in dwords. Only three indirect indices
 * are accepted. The outer wrapper checks dwords and the inner callbacks
 * check byte addresses after the linked driver's conversion. */
static u32 bases[] = { 0, 0x14, 0xd20, 0x10400, 0x241b000, 0x4040000 };
static struct amdgpu_device dev;
static u32 route;
static unsigned events, unexpected;
enum { ENTRY0 = 0x507a40, ENTRY2 = 0x507a42, ENTRY3 = 0x507a43 };

static bool allowed(struct amdgpu_device *d, u32 reg, u32 flags, bool write)
{
	if (d == &dev && !flags && !d->rmmio && d->rmmio_size == 0x100000 &&
	    (reg == ENTRY2 || (write && (reg == ENTRY0 || reg == ENTRY3))) &&
	    reg > d->rmmio_size / 4)
		return true;
	++unexpected;
	return false;
}

u32 __wrap_amdgpu_device_rreg(struct amdgpu_device *d, u32 reg, u32 flags)
{
	return allowed(d, reg, flags, false) ? xkpi_real_rreg(d, reg, flags) : 0;
}

void __wrap_amdgpu_device_wreg(struct amdgpu_device *d, u32 reg, u32 value, u32 flags)
{
	if (allowed(d, reg, flags, true))
		xkpi_real_wreg(d, reg, value, flags);
}

static u32 ram_read(struct amdgpu_device *d, u32 byte)
{
	if (d != &dev || d->no_hw_access || byte != 0x141e908 ||
	    events < 2 || (events & 1))
		++unexpected;
	++events;
	return route;
}

static void ram_write(struct amdgpu_device *d, u32 byte, u32 value)
{
	if (d != &dev || d->no_hw_access)
		++unexpected;
	if (!events) {
		if (byte != 0x141e900 || value != 0x30000007)
			++unexpected;
	} else if (events == 1) {
		if (byte != 0x141e90c || value != 0x3000000d)
			++unexpected;
	} else if (byte != 0x141e908 || !(events & 1)) {
		++unexpected;
	} else {
		route = value;
	}
	++events;
}

int main(void)
{
	CHECK(!xkpi_init(0) && !unexpected && !events);
	dev.reg_offset[NBIO_HWIP][0] = bases;
	dev.rmmio_size = 0x100000;
	dev.pcie_rreg = ram_read;
	dev.pcie_wreg = ram_write;
	dev.nbio.funcs = &nbio_v4_3_funcs;
	soc21_init_doorbell_index(&dev);
	unsigned first = dev.doorbell_index.sdma_engine[0] * 2;
	unsigned next = dev.doorbell_index.sdma_engine[1] * 2;
	unsigned stride = dev.doorbell_index.sdma_doorbell_range;
	CHECK(first == 512 && next == 532 && stride == 20 && first + stride == next);
	CHECK(!dev.rmmio && !dev.pdev && !unexpected && !events);

	dev.nbio.funcs->gc_doorbell_init(&dev);
	CHECK(events == 2 && !unexpected);
	route = 0x89fffffe; /* an old range and unrelated bits */
	dev.nbio.funcs->sdma_doorbell_range(&dev, 1, true, next, stride);
	CHECK(events == 2 && !unexpected && route == 0x89fffffe);
	dev.no_hw_access = true;
	dev.nbio.funcs->sdma_doorbell_range(&dev, 0, true, first, 2 * stride);
	CHECK(events == 2 && !unexpected && route == 0x89fffffe);
	dev.no_hw_access = false;

	for (unsigned pass = 0; pass < 2; ++pass) {
		dev.nbio.funcs->sdma_doorbell_range(&dev, 0, true, first, 2 * stride);
		CHECK(events == 4 + pass * 2 && !unexpected && route == 0x3851005d);
	}
	/* Removing a range clears its size. ENABLE remains set. */
	dev.nbio.funcs->sdma_doorbell_range(&dev, 0, false, first, 2 * stride);
	CHECK(events == 8 && !unexpected && route == 0x3801005d && !(route & SIZE_MASK));
	/* Every owned bit must be replaced and every other bit preserved.
	 * Check both polarities, including FENCE_ENABLE and reserved bits. */
	for (unsigned i = 0; i < 64; ++i) {
		u32 bit = 1u << (i % 32);
		route = i < 32 ? bit : ~bit;
		u32 expected = 0x3051001d | (route & 0x0e000040);
		dev.nbio.funcs->sdma_doorbell_range(&dev, 0, true, first, 2 * stride);
		CHECK(events == 10 + i * 4 && !unexpected && route == expected);
		dev.nbio.funcs->sdma_doorbell_range(&dev, 0, false, first, 2 * stride);
		CHECK(events == 12 + i * 4 && !unexpected && route == (expected & ~SIZE_MASK));
	}
	printf("SOC21 and NBIO 4.3: GC and two SDMA slots, size cleared with enable retained, RAM only\n");
	return 0;
}
