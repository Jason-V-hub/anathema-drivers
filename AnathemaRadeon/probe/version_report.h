// SPDX-License-Identifier: MIT
#ifndef RP_VERSION_REPORT_H
#define RP_VERSION_REPORT_H

#include "radeon_probe.h"
#include "amd/soc15_hw_ip.h"

// Use the same formatter in P0 and the host test. Preserve the original
// field order and trailing space for readers of the Versions property.
typedef int rp_print_fn(char *, size_t, const char *, ...) __attribute__((format(printf, 3, 4)));

static inline void rp_format_versions(const struct rp_result *r, char *out, size_t size, rp_print_fn *print)
{
	static const struct { unsigned id; const char *name; } keys[] = {
		{GC_HWID, "GC"}, {DMU_HWID, "DCN"}, {MP0_HWID, "PSP"}, {MP1_HWID, "SMU"},
		{SDMA0_HWID, "SDMA"}, {VCN_HWID, "VCN"}, {VPE_HWID, "VPE"}, {NBIF_HWID, "NBIF"},
		{MMHUB_HWID, "MMHUB"}
	};
	if (!size) return;
	size_t at = 0;
	out[0] = 0;
	for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
		int v = rp_version(r, keys[i].id);
		if (v < 0) continue;
		int n = print(out + at, size - at, "%s %d.%d.%d ", keys[i].name, v >> 16, (v >> 8) & 255, v & 255);
		if (n < 0 || (size_t)n >= size - at) {
			out[at] = 0;  // Only publish complete fields.
			break;
		}
		at += n;
	}
}
#endif
