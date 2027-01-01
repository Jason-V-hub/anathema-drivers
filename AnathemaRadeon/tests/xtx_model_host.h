// SPDX-License-Identifier: MIT
// CPU-only C8 modes for discovery_host.c. One fixture per process.
#pragma once
#include <stdlib.h>
#include <string.h>
#include "../user/xtx/verify.h"
#include "xtx_model_cases.h"

enum xtx_model_case discovery_model;
const unsigned xtx_payload_bytes = XTX_BYTES;
int xtx_packet(uint32_t *, uint64_t, uint64_t);

// The client accepts buffer bases and adds the guard. The ring emitter
// receives payload addresses directly. Match all seven words and padding.
int discovery_packet_matches(const uint32_t *words, uint64_t src, uint64_t dst)
{
	uint32_t client[8] = {0};
	return src >= XTX_GUARD && dst >= XTX_GUARD &&
	    !xtx_packet(client, src - XTX_GUARD, dst - XTX_GUARD) &&
	    !memcmp(client, words, sizeof(client));
}
#include "xtx_payload_trial.h"

#define XTX_LOCAL_PINS 1
#include "xtx_c8_host_files.h"
#undef XTX_LOCAL_PINS

const char anx_fw_dir[] = "";
const struct anx_fw_pin anx_fw_pins[] = {{0, 0, {0}}};
static struct xtx_c8_bridge provider;
static char model_expected[64];
static const void *client_image;
static size_t client_size;
static unsigned client_releases;

static int select_model(const char *name)
{
	static const struct { const char *name; enum xtx_model_case which; } models[] = {
		{ "dgpu-c8-model-stall0", STALL0 },
		{ "dgpu-c8-model-stall1", STALL1 },
		{ "dgpu-c8-model-start", START_BOTH },
		{ "dgpu-c8-model-late-base", LATE_BASE },
		{ "dgpu-c8-model-late-rptr", LATE_RPTR },
		{ "dgpu-c8-model-late-wptr", LATE_WPTR },
		{ "dgpu-c8-model-late-route", LATE_ROUTE },
	};
	for (unsigned i = 0; i < sizeof(models) / sizeof(*models); ++i) {
		if (strcmp(name, models[i].name)) continue;
		discovery_model = models[i].which;
		return 1;
	}
	return 0;
}

static int load_provider(const char *dir)
{
	_Static_assert(XTX_C8_COUNT == 11, "complete C8 set");
	if (dir[0] != '/') return -1;
	int fd = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
	if (fd < 0) { perror(dir); return -1; }
	int result = -1;
	for (size_t i = 0; i < XTX_C8_COUNT; ++i) {
		if (read_pin(fd, i)) {
			fprintf(stderr, "Missing or invalid %s\n", xtx_c8_pins[i].name);
			goto done;
		}
	}
	assert(!xtx_c8_bridge_init(&provider));
	int why = xtx_c8_bridge_load(&provider, &local_ops);
	if (why) {
		fprintf(stderr, "C8 intake refused: %s\n", xtx_files_text(why));
		assert(!xtx_c8_bridge_fini(&provider));
		goto done;
	}
	assert(xtx_c8_bridge_count(&provider) == XTX_C8_COUNT);
	// A ready count alone cannot establish every lookup. Require every
	// provider loan to match the independently loaded file, then drop it.
	for (size_t i = 0; i < XTX_C8_COUNT; ++i) {
		const struct xtx_fw_pin *pin = &xtx_c8_pins[i];
		const void *loan = NULL;
		size_t n = 0;
		assert(!xtx_c8_bridge_lookup(&provider, pin->name, &loan, &n));
		assert(loan && loan != local[i] && n == pin->size && !memcmp(loan, local[i], n));
		assert(!xtx_c8_bridge_release(&provider, pin->name, loan, n));
	}
	result = 0;
done:
	close(fd);
	for (size_t i = 0; i < XTX_C8_COUNT; ++i) {
		free(local[i]);
		local[i] = NULL;
	}
	return result;
}

// Drop the entire provider before returning the copy to the driver.
static void *take_copy(const char *name, int fail)
{
	const void *loan;
	size_t n;
	assert(!xtx_c8_bridge_lookup(&provider, name, &loan, &n));
	const struct xtx_fw_pin *pin = &xtx_c8_pins[xtx_c8_bridge_index(name)];
	assert(n == pin->size && xtx_c8_sdma_layout(loan, n));
	void *copy = fail ? NULL : malloc(n);
	if (copy) memcpy(copy, loan, n);
	assert(!xtx_c8_bridge_release(&provider, name, loan, n));
	if (!copy) return NULL;
	assert(!xtx_c8_bridge_fini(&provider));
	uint8_t hash[32];
	anx_fw_sha256(copy, n, hash);
	assert(!memcmp(hash, pin->sha256, sizeof(hash)) && xtx_c8_sdma_layout(copy, n));
	return copy;
}

void __real_xb_firmware_release(const char *, const void *, size_t);
void __wrap_xb_firmware_release(const char *name, const void *data, size_t size)
{
	if (discovery_model) {
		assert(!strcmp(name, model_expected) && client_image && data == client_image && size == client_size);
		assert(!client_releases);
		++client_releases;
		client_image = NULL;
	}
	__real_xb_firmware_release(name, data, size);
}

static int model_firmware(const char *name, const void **data, size_t *size)
{
	printf("SDMA requested %s, P0 predicted %s\n", name, model_expected);
	assert(!strcmp(name, model_expected));
	++discovery_requests;
	*data = NULL;
	*size = 0;
	assert(discovery_requests == 1 && !strcmp(name, "amdgpu/sdma_6_0_0.bin"));
	assert(!take_copy(name, 1));
	assert(provider.files.state == XTX_FILES_READY);
	client_image = take_copy(name, 0);
	if (!client_image) {
		assert(!xtx_c8_bridge_fini(&provider));
		return -1;
	}
	*data = client_image;
	*size = client_size = xtx_c8_le32(client_image);
	return 0;
}

static int run_model(const char *mode, const char *dir)
{
	enum { slots = sizeof(dgpu) / sizeof(*dgpu) };
	struct ipdef two[slots + 1];
	memcpy(two, dgpu, sizeof(dgpu));
	two[slots] = (struct ipdef){43, 0, 6, 0, 0, 0, 0, 4};
	two[0].nbase = two[4].nbase = 4;
	size_t n = build(two, slots + 1, 3, 0);

	// GC and both SDMAs share the first segment. Keep the other
	// synthetic bases distinct so record mixups are visible.
	assert(n == 0x174 && xtx_c8_le32(bin + 0xbc) == 0x1000);
	assert(xtx_c8_le32(bin + 0x110) == 0x5000 && xtx_c8_le32(bin + 0x164) == 0x9000);
	w32(0xbc, 0x1260);
	w32(0x110, 0x1260);
	w32(0x164, 0x1260);
	w16(14, sum(0x60, n - 0x60));
	n = add_empty_harvest(n);

	struct rp_result result;
	char error[128], prefix[32];
	assert(!rp_parse_discovery(bin, n, &result, error, sizeof(error)));
	assert(result.ip_version == 3 && result.num_dies == 1 && result.count == slots + 1);
	for (int i = 0; i < result.count; ++i) {
		const struct rp_block *b = &result.block[i];
		assert(b->hw_id == two[i].hw && !b->die && !b->instance && !b->harvest);
		assert(b->num_base == two[i].nbase);
		if (b->num_base == 4) {
			const unsigned base = 0x1000 * (i + 1);
			assert(b->base0 == 0x1260 && b->base1 == base + 1 && b->base2 == base + 2);
		}
	}
	assert(rp_version(&result, 11) == RP_IP_VERSION(11, 0, 0));
	assert(rp_version(&result, 42) == RP_IP_VERSION(6, 0, 0));
	assert(rp_version(&result, 43) == RP_IP_VERSION(6, 0, 0));
	assert(rp_ucode_prefix(&result, 42, prefix, sizeof(prefix)));
	assert(!strcmp(prefix, "sdma_6_0_0"));
	snprintf(model_expected, sizeof(model_expected), "amdgpu/%s.bin", prefix);
	assert(!xkpi_init(0));
	if (load_provider(dir)) return 1;
	assert(!amd_discovery_test(bin, sizeof(bin), rp_version(&result, 11), rp_version(&result, 42), 0, 6));
	assert(discovery_requests == 1 && !client_image && client_releases == 1);
	assert(!provider.lock && !xtx_c8_bridge_count(&provider));
	printf("Host C8: provider closed before SDMA consumed the private image, released once\n");
	printf("CPU discovery comparison passed (%s, pinned SDMA image, no hardware)\n", mode);
	return 0;
}
