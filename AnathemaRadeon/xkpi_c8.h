/* SPDX-License-Identifier: MIT */
#ifndef ANATHEMA_C8_H
#define ANATHEMA_C8_H
struct xkpi_c8_device {
	void *xb;
	const volatile unsigned *runtime;
	unsigned fb_base, fb_top, fb_offset, vram_mb;
	unsigned idle, vram_ranges, local_opt, lsdma, ls_base[2];
	unsigned seed, bad, primed, attempts, before, after, command, copied;
	unsigned long long ls_src, ls_dst;
	int sw_error;
	const char *stage;
};
int xkpi_c8_start(void *);
#endif
