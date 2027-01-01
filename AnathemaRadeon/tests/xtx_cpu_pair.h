/* SPDX-License-Identifier: MIT */
#pragma once

/* Shared by the plain C verifier and the driver test translation unit.
 * The identity DMA cookies belong to xb_host only. A command or page table
 * entry is never converted to a CPU pointer. Slots are in client order. */
struct xtx_cpu_pair {
	uint8_t *page[32];
	uint64_t dma[32];
};
void discovery_seed_pair(const struct xtx_cpu_pair *, unsigned, unsigned);
int discovery_check_pair(const struct xtx_cpu_pair *, unsigned, unsigned, int);
int discovery_payload_trial(const uint32_t *, const uint64_t *, uint64_t,
    unsigned, unsigned, unsigned *, const struct xtx_cpu_pair *);
