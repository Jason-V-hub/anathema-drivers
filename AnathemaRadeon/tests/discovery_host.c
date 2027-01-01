// SPDX-License-Identifier: MIT
// One process per fixture. Both parsers see the same synthetic bytes.
#ifdef NDEBUG
#error "This comparison requires active assertions"
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include <assert.h>
#include <stdio.h>
#include "probe/host-tests/discovery_fixture.h"
#include "xtx_training_layout.h"

int discovery_model_order(void);
int discovery_sdma_idle(void);
int xkpi_init(int);
int discovery_tt_trial(void);
int discovery_pairs_trial(void);
int amd_discovery_test(const uint8_t *, size_t, unsigned gc, unsigned sdma, int apu, unsigned slot);

int discovery_coherent_trial(void);

static const struct ipdef apu[] = {
	{11, 0, 10, 3, 6, 0, 0, 3}, {271, 0, 3, 1, 5, 0, 0, 3}, {255, 0, 13, 0, 5, 0, 0, 3},
	{1, 0, 13, 0, 5, 0, 0, 3}, {42, 0, 5, 2, 6, 0, 0, 3}, {12, 0, 3, 1, 2, 0, 0, 3},
	{34, 0, 2, 3, 0, 0, 0, 3}, {40, 0, 5, 2, 1, 0, 0, 3},
};
static const struct ipdef dgpu[] = {
	{11, 0, 11, 0, 0, 0, 0, 3}, {271, 0, 3, 2, 0, 0, 0, 3}, {255, 0, 13, 0, 0, 0, 0, 3},
	{1, 0, 13, 0, 0, 0, 0, 3}, {42, 0, 6, 0, 0, 0, 0, 3}, {12, 0, 4, 0, 0, 0, 0, 3},
	{34, 0, 3, 0, 0, 0, 0, 3}, {40, 0, 6, 0, 0, 0, 0, 3},
};

// First requests with no images available. GC 11 MES retries with another name when the first is missing.
static const struct trial {
	const char *name, *group;
	unsigned slot;
	const char *integrated, *discrete, *retry;
} trials[] = {
	{ "sdma", "SDMA", 6, "sdma_5_2_6", "sdma_6_0_0", NULL },
	{ "psp", "PSP", 3, "psp_13_0_5_toc", "psp_13_0_0_sos", NULL },
	{ "smu", "SMU", 4, NULL, "smu_13_0_0", NULL },
	{ "gfx", "GC", 5, "gc_10_3_6_pfp", "gc_11_0_0_pfp", NULL },
	{ "mes", "GC", 9, NULL, "gc_11_0_0_mes_2", "gc_11_0_0_mes" },
};
static const struct trial *trial;
static const char *expected[2];
static unsigned listed[2];
int discovery_requests;

// P0 lists candidates by block. Their order is independent of amdgpu's requests.
static void candidate(void *ctx, const char *block, const char *file)
{
	(void)ctx;
	if (strcmp(block, trial->group)) return;
	for (unsigned i = 0; i < 2; i++)
		if (expected[i] && !strcmp(expected[i], file)) listed[i]++;
}

// An empty harvest table for the v3 and v4 records.
static size_t add_empty_harvest(size_t n)
{
	const unsigned bytes = 8 + 32 * 4;
	assert(n + bytes <= sizeof(bin));
	w32(n, 0x56524148); w32(n + 4, 1);
	w16(28, n); w16(30, sum(n, bytes)); w16(32, bytes);
	n += bytes;
	w16(10, n); w16(8, sum(10, n - 10));
	return n;
}

#include "xtx_model_host.h"

// Only the explicit model modes supply an image. Ignore firmware search paths.
int __wrap_xb_firmware(const char *name, const void **data, size_t *size)
{
	if (discovery_model) return model_firmware(name, data, size);
	char path[64];
	(void)data;
	(void)size;
	assert(discovery_requests < 2 && expected[discovery_requests]);
	snprintf(path, sizeof(path), "amdgpu/%s.bin", expected[discovery_requests]);
	printf("%s requested %s, P0 lists %s\n", trial->name, name, path);
	assert(!strcmp(name, path));
	++discovery_requests;
	return -1;
}

int main(int argc, char **argv)
{
	if (argc == 2 && !strcmp(argv[1], "tt-pairs"))
		return xkpi_init(0) || discovery_pairs_trial();
	if (argc == 2 && !strcmp(argv[1], "tt-rollback")) {
		if (xkpi_init(0) || discovery_tt_trial()) return 1;
		puts("CPU TT rollback passed at every page, including clean retries");
		return 0;
	}
	if (argc == 2 && !strcmp(argv[1], "training-layout"))
		return xkpi_init(0) || training_comparison();
	struct rp_result result;
	if (argc == 2 && !strcmp(argv[1], "coherent-pages")) {
		if (xkpi_init(0) || discovery_coherent_trial()) return 1;
		puts("CPU DMA contiguity and clean retries passed");
		return 0;
	}
	char error[128], prefix[32];
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc == 2 && !strcmp(argv[1], "sdma-idle"))
		return xkpi_init(0) || discovery_sdma_idle();
	if (argc == 2 && !strcmp(argv[1], "sdma-order")) {
		if (discovery_model_order()) return 1;
		puts("CPU model rejected high-bit truncation, late programming and an early halt");
		return 0;
	}
	if (argc == 3 && select_model(argv[1])) return run_model(argv[1], argv[2]);
	if ((argc != 2 && argc != 3) || (strcmp(argv[1], "apu") && strcmp(argv[1], "dgpu"))) return 2;
	const int integrated = !strcmp(argv[1], "apu");
	const char *which = argc == 3 ? argv[2] : "sdma";
	for (unsigned i = 0; i < sizeof(trials) / sizeof(*trials); i++)
		if (!strcmp(which, trials[i].name)) trial = &trials[i];
	if (!trial || (integrated && !strcmp(which, "mes"))) return 2;
	expected[0] = integrated ? trial->integrated : trial->discrete;
	expected[1] = trial->retry;
	_Static_assert(sizeof(apu) == sizeof(dgpu), "same number of blocks");
	size_t n = build(integrated ? apu : dgpu, sizeof(apu) / sizeof(*apu), integrated ? 4 : 3, integrated);
	n = add_empty_harvest(n);

	assert(!rp_parse_discovery(bin, n, &result, error, sizeof(error)));
	assert(rp_ucode_prefix(&result, 42, prefix, sizeof(prefix)));
	assert(!strcmp(prefix, integrated ? "sdma_5_2_6" : "sdma_6_0_0"));
	assert(rp_firmware(&result, candidate, NULL) > 0);
	for (unsigned i = 0; i < 2; i++) assert(listed[i] == !!expected[i]);
	assert(!xkpi_init(0));
	assert(!amd_discovery_test(bin, sizeof(bin), rp_version(&result, 11), rp_version(&result, 42), integrated, trial->slot));
	assert(discovery_requests == !!expected[0] + !!expected[1]);
	printf("CPU discovery comparison passed (%s %s, no image supplied)\n", argv[1], which);
	return 0;
}
