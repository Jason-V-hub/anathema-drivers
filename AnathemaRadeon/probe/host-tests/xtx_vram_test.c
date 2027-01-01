// SPDX-License-Identifier: MIT
// Synthetic, offline checks for the XTX VRAM layout.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../xtx_vram.h"
#include "../radeon_probe.h"

#define TEST_KIB UINT64_C(1024)
#define TEST_MIB (1024 * TEST_KIB)
#define TEST_SIZE (24560 * TEST_MIB)

#define CHECK(expr) do {                                                \
	if (!(expr)) {                                                  \
		fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #expr); \
		return EXIT_FAILURE;                                    \
	}                                                               \
} while (0)

static struct xtx_vbios_info valid_info(void)
{
	struct xtx_vbios_info v;
	xtx_vbios_info_reset(&v, XTX_VBIOS_OK);
	v.fwinfo_frev = 3;
	v.fwinfo_crev = 4;
	v.fwinfo_size = 88;
	v.fw_reserved_present = 1;
	v.fw_reserved_kib = 16 * 1024;
	v.firmware_capability = 0x400u;
	v.mem_training = XTX_VBIOS_SET;
	return v;
}

// Supply the expected C2P address independently of the alignment algorithm.
static int accepts(struct xtx_vbios_info v, uint32_t reserved_kib, uint64_t c2p)
{
	struct xtx_vram_map m;
	memset(&m, 0xa5, sizeof m);
	v.fw_reserved_kib = reserved_kib;
	return xtx_vram_layout(&v, TEST_SIZE, &m) == 1 &&
	       m.low_end == 32 * TEST_MIB &&
	       m.reserved_start == TEST_SIZE - reserved_kib * TEST_KIB &&
	       m.discovery_start == TEST_SIZE - 64 * TEST_KIB &&
	       m.runtime_start == TEST_SIZE - TEST_MIB &&
	       m.p2c_start == (c2p ? TEST_SIZE - 32 * TEST_KIB : 0) &&
	       m.c2p_start == c2p && m.training_bytes == (c2p ? 4096u : 0u);
}

static int rejects(const struct xtx_vbios_info *v, uint64_t size)
{
	const struct xtx_vbios_info good = valid_info();
	struct xtx_vram_map m;
	// Reuse a successful map so every field must be cleared on failure.
	return xtx_vram_layout(&good, TEST_SIZE, &m) == 1 &&
	       xtx_vram_layout(v, size, &m) == 0 &&
	       m.low_end == 0 && m.reserved_start == 0 &&
	       m.discovery_start == 0 && m.runtime_start == 0 &&
	       m.p2c_start == 0 && m.c2p_start == 0 && m.training_bytes == 0;
}

#define REJECT_FIELD(field, value) do {               \
	struct xtx_vbios_info bad = valid_info();      \
	bad.field = (value);                           \
	CHECK(rejects(&bad, TEST_SIZE));               \
} while (0)

int main(void)
{
	const uint32_t total_kib = UINT32_C(24560) * 1024;
	const uint32_t above_low_kib = total_kib - 32u * 1024;
	struct xtx_vbios_info v = valid_info();

	// Check the actual P0 read extent independently of the VRAM layout.
	struct xtx_vram_map region;
	CHECK(xtx_vram_layout(&v, TEST_SIZE, &region));
	CHECK(region.discovery_start == TEST_SIZE - RP_DISCOVERY_TMR_OFFSET);
	CHECK(region.discovery_start + RP_DISCOVERY_TMR_SIZE + 22 * TEST_KIB == region.p2c_start);
	CHECK(region.p2c_start + region.training_bytes == TEST_SIZE - 28 * TEST_KIB);

	// The reverse direction has its own page below the reservation.
	CHECK(accepts(v, 16 * 1024, TEST_SIZE - 17 * TEST_MIB));
	CHECK(accepts(v, 1024, TEST_SIZE - 2 * TEST_MIB));
	CHECK(accepts(v, 1025, TEST_SIZE - 2 * TEST_MIB));
	CHECK(accepts(v, 1536, TEST_SIZE - 2 * TEST_MIB));
	CHECK(accepts(v, 2048, TEST_SIZE - 3 * TEST_MIB));

	// A 4 KiB gap fits exactly. Shorter gaps overlap the top range.
	CHECK(accepts(v, 2044, TEST_SIZE - 2 * TEST_MIB));
	REJECT_FIELD(fw_reserved_kib, 2045);
	REJECT_FIELD(fw_reserved_kib, 2046);
	REJECT_FIELD(fw_reserved_kib, 2047);
	// Signed byte-count limit and a value that could wrap to 16 MiB.
	CHECK(accepts(v, (1u << 21) - 4, TEST_SIZE - 2048 * TEST_MIB));
	REJECT_FIELD(fw_reserved_kib, 1u << 21);
	REJECT_FIELD(fw_reserved_kib, (1u << 22) + 16384u);
	REJECT_FIELD(fw_reserved_kib, above_low_kib - 4);
	REJECT_FIELD(fw_reserved_kib, above_low_kib - 3);
	REJECT_FIELD(fw_reserved_kib, above_low_kib);

	REJECT_FIELD(fw_reserved_kib, 0);
	REJECT_FIELD(fw_reserved_kib, 64);
	REJECT_FIELD(fw_reserved_kib, 1023);
	REJECT_FIELD(fw_reserved_kib, total_kib - 1);
	REJECT_FIELD(fw_reserved_kib, total_kib);
	REJECT_FIELD(fw_reserved_kib, total_kib + 1);
	REJECT_FIELD(fw_reserved_kib, total_kib + 32u * 1024);
	REJECT_FIELD(fw_reserved_kib, UINT32_MAX);

	CHECK(xtx_vram_layout(&v, TEST_SIZE, NULL) == 0);
	CHECK(rejects(NULL, TEST_SIZE));
	CHECK(rejects(&v, 0));
	CHECK(rejects(&v, TEST_SIZE - 1));
	CHECK(rejects(&v, TEST_SIZE + 1));
	CHECK(rejects(&v, 24576 * TEST_MIB));
	CHECK(rejects(&v, TEST_SIZE + 4096 * TEST_MIB));
	CHECK(rejects(&v, UINT64_MAX));

	REJECT_FIELD(status, XTX_VBIOS_ERR_TRUNCATED);
	REJECT_FIELD(status, XTX_VBIOS_ERR_UNSUPPORTED_VERSION);
	REJECT_FIELD(fwinfo_frev, 2);
	REJECT_FIELD(fwinfo_crev, 3);
	REJECT_FIELD(fwinfo_crev, 5);
	REJECT_FIELD(fwinfo_size, 87);
	REJECT_FIELD(fw_reserved_present, 0);
	REJECT_FIELD(fw_reserved_present, 2);
	REJECT_FIELD(mem_training, XTX_VBIOS_UNKNOWN);
	REJECT_FIELD(mem_training, XTX_VBIOS_CLEAR);
	REJECT_FIELD(firmware_capability, 0);

	v.mem_training = XTX_VBIOS_CLEAR;
	v.firmware_capability = 0;
	CHECK(accepts(v, 1024, 0));
	CHECK(accepts(v, 16 * 1024, 0));

	// Unrelated bits and other fields carrying 0x400 are decoys.
	v.mem_training = XTX_VBIOS_SET;
	v.fwinfo_size = 108;
	v.firmware_capability = 0x80000600u;
	CHECK(accepts(v, 16 * 1024, TEST_SIZE - 17 * TEST_MIB));
	v.firmware_capability = 0x80000200u;
	v.firmware_revision = 0x400u;
	v.pptable_id = 0x400u;
	CHECK(rejects(&v, TEST_SIZE));
	v.mem_training = XTX_VBIOS_UNKNOWN;
	CHECK(rejects(&v, TEST_SIZE));
	v.mem_training = XTX_VBIOS_CLEAR;
	CHECK(accepts(v, 16 * 1024, 0));
	CHECK(accepts(v, 2047, 0));
	CHECK(accepts(v, (1u << 21) - 1, 0));
	v.fw_reserved_kib = 1u << 21;
	CHECK(rejects(&v, TEST_SIZE));
	v.fw_reserved_kib = above_low_kib + 1;
	CHECK(rejects(&v, TEST_SIZE));
	v.fw_reserved_kib = 1023;
	CHECK(rejects(&v, TEST_SIZE));
	return EXIT_SUCCESS;
}
