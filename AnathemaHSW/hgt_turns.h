// The driver's own two clients in turn (boot argument an...test=N), Broadwell: what one of them sends each round. tests/copyjob.h has Haswell's, by a shader: its commands are shorter ones and
// Broadwell's parser refuses them. Here the command streamer copies (MI_COPY_MEM_MEM: Mesa's genxml/gen80.xml, MIT; Haswell has no such command). SPDX-License-Identifier: MIT
#pragma once
#include "hgt_regs.h"
// b: the batch's page. The word at from goes to to, then value to from. Bytes
static inline uint32_t hgtTurnJob(uint32_t *b, uint32_t from, uint32_t to, uint32_t value)
{
	uint32_t *p = b;
	*p++ = MI(0x2e, 3); *p++ = to; *p++ = 0; *p++ = from; *p++ = 0;
	p = putStore(p, 0, from, value);
	*p++ = MI(OP_BATCH_END, 0);
	if ((p - b) & 1) *p++ = 0;
	return (uint32_t)((char *)p - (char *)b);
}
