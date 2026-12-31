// SPDX-License-Identifier: MIT
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
#include <string>
extern "C" {
#endif
void *bdwNew(uint64_t *gtt, uint32_t *(*ram)(void *, uint64_t), void *of);
void bdwEnd(void *);
void bdwTable(void *, uint64_t (*entry)(void *of, uint32_t n));      // the global table is another device's
bool bdwShader(void *);                          // a client had a shader run
unsigned bdwActed(void *);                      // how often the driver met a planted fault
#define BDW_RP_STATE_CAP 0x145998               // sim.cpp checks it
#define BDW_FOUND_ENTRY 0x8c001001ull
void bdwPower(void *);
uint32_t bdwRead(void *, uint32_t reg, uint64_t now);
void bdwWrite(void *, uint32_t reg, uint32_t value, uint64_t now);
void bdwFault(void *, const char *what);        // none, silent (every read says ffffffff), frozen, never (a reset is never ready), hang (now, a reset ends it), hangs (every job, also after a reset), odd=N (one of N reads says something else), readonly, skip (clients' drawing is passed over and counted)
void bdwSaid(void *, char *to, size_t n);
#ifdef __cplusplus
}
#endif
