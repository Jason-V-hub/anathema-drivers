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
void bdwPower(void *);
uint32_t bdwRead(void *, uint32_t reg, uint64_t now);
void bdwWrite(void *, uint32_t reg, uint32_t value, uint64_t now);
void bdwFault(void *, const char *what);        // none, frozen, never (a reset is never ready), hang, odd=N (one of N reads says something else), readonly, skip (clients' drawing is passed over and counted)
void bdwSaid(void *, char *to, size_t n);
#ifdef __cplusplus
}
#endif
