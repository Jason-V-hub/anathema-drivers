/* SPDX-License-Identifier: MIT */
/* The shaders of xkpi_wipe.c, GC 9, written as words (the text beside them is LLVM's; tests/wipe_code.py reads the words back with LLVM and
 * runs them on a small model of one unit's registers).
 *
 * MEETING. 40 waves must stand in a unit at the same time, or one that ends early leaves its registers to a later one, and others are never
 * overwritten. s_barrier can't do that: "Barriers do not work for >16 waves per workgroup" (AMD, gfx_v9_4_2_cleaner_shader.asm, MIT), and on
 * a real Cezanne (2026-12-29) two complete groups of 20 stood at one for ever. So each wave writes the number of this wipe into a place that
 * belongs to its slot, by the hardware's own number for unit, SIMD and slot (HW_ID), and stays until all 40 places of its unit have it (the
 * way of gfx_v9_4_2_do_sgprs_init, which holds waves with a word in memory). So a wipe that ended has had all 40 there at once, and as they
 * hold 80 scalar registers each, all 800 of each SIMD were theirs. One that can't get them doesn't end, and then nobody is let on. */
#ifndef XKPI_WIPE_CODE_H
#define XKPI_WIPE_CODE_H

enum { WIPE_V, WIPE_S, FILL_V, FILL_S, READ_V, READ_S, LOOSE_S, WIPE_CODES };	/* LOOSE_S: scalar registers without the meeting, for tests only */
enum { WIPE_SCALARS = 80, WIPE_PATTERN = 0x5a5a5a5a };
enum { HERE_UNIT = 9, FOUND_UNIT = 10, WIPE_UNITS = 128 };	/* log2 bytes for a unit in the tables; HW_ID's 7 bits for unit, array and engine */

struct wipe_at {
	unsigned long long number;	/* the word with the number of this wipe */
	unsigned long long here;	/* [unit][0..63]: number, from the scalar waves, by SIMD * 16 + slot. [unit][64..127]: the same from the vector waves */
	unsigned long long found_s;	/* [unit][0..127]: READ_S: registers that aren't zero, by SIMD * 16 + slot */
	unsigned long long found_v;	/* [unit][0..255]: READ_V: vector registers, and words of shared memory << 16, by SIMD * 64 + lane */
};

#define W(x) (c[n++] = (x))

/* s[0:1] = table + this unit's part. Changes s2 */
static unsigned int
code_place(unsigned int *c, unsigned int n, unsigned long long table, int shift)
{
	W(0xbe8000ff), W((unsigned int)table);			/* s_mov_b32 s0, lo */
	W(0xbe8100ff), W((unsigned int)(table >> 32));		/* s_mov_b32 s1, hi */
	W(0xb8823204);						/* s_getreg_b32 s2, hwreg(HW_REG_HW_ID, 8, 7) */
	W(0x8e020002 | (0x80 + shift) << 8);			/* s_lshl_b32 s2, s2, shift */
	W(0x80000200), W(0x82018001);				/* s_add_u32 s0, s0, s2; s_addc_u32 s1, s1, 0 */
	return (n);
}

/* v0 = lane, v1 = lane * 4, v2 = the number, s4 = SIMD * 16 + slot, s[0:1] = the unit's part of here. Changes s2, s3, v3 */
static unsigned int
code_who(unsigned int *c, unsigned int n, const struct wipe_at *at)
{
	n = code_place(c, n, at->here, HERE_UNIT);
	W(0xbe8200ff), W((unsigned int)at->number);		/* s_mov_b32 s2, lo */
	W(0xbe8300ff), W((unsigned int)(at->number >> 32));	/* s_mov_b32 s3, hi */
	W(0xb8842804);						/* s_getreg_b32 s4, hwreg(HW_REG_HW_ID, 0, 6) */
	W(0xd28c0000), W(0x000100c1);				/* v_mbcnt_lo_u32_b32 v0, -1, 0 */
	W(0xd28d0000), W(0x000200c1);				/* v_mbcnt_hi_u32_b32 v0, -1, v0 */
	W(0x24020082), W(0x7e060280);				/* v_lshlrev_b32 v1, 2, v0; v_mov_b32 v3, 0 */
	W(0xdc518000), W(0x02020003);				/* global_load_dword v2, v3, s[2:3] glc */
	W(0xbf8c0000);						/* s_waitcnt 0 */
	return (n);
}

/* all 40 are here. Changes s0-s7, v0-v3, vcc */
static unsigned int
code_meet(unsigned int *c, unsigned int n, const struct wipe_at *at)
{
	unsigned int again, back;

	n = code_who(c, n, at);
	W(0xbe8600ff), W(0x03ff03ff);				/* s_mov_b32 s6, 10 slots of two SIMDs */
	W(0xbe8700ff), W(0x03ff03ff);				/* s_mov_b32 s7 */
	W(0x7d940004), W(0xbefe016a);				/* v_cmp_eq_u32 vcc, s4, v0; s_mov_b64 exec, vcc: the lane with the slot's number */
	W(0xdc708000), W(0x00000201);				/* global_store_dword v1, v2, s[0:1] */
	W(0xbf8c0000), W(0xbefe01c1);				/* s_waitcnt 0; s_mov_b64 exec, -1 */
	again = n;
	W(0xbf8e0001);						/* s_sleep 1 */
	W(0xdc518000), W(0x03000001);				/* global_load_dword v3, v1, s[0:1] glc: each lane one slot */
	W(0xbf8c0000), W(0x7d940702);				/* s_waitcnt 0; v_cmp_eq_u32 vcc, v2, v3 */
	W(0x86ea066a), W(0xbf12066a);				/* s_and_b64 vcc, vcc, s[6:7]; s_cmp_eq_u64 vcc, s[6:7] */
	back = again - (n + 1);
	W(0xbf840000 | (back & 0xffff));			/* s_cbranch_scc0 again */
	return (n);
}

/* s<i>, or v<i> and the shared memory, = 0 or the pattern */
static unsigned int
code_scalars(unsigned int *c, unsigned int n, int pattern)
{
	unsigned int i;

	for (i = 0; i < WIPE_SCALARS; i++) {
		W(0xbe800000 | i << 16 | (pattern ? 0xff : 0x80));	/* s_mov_b32 s<i>, */
		if (pattern)
			W(WIPE_PATTERN);
	}
	return (n);
}

static unsigned int
code_vectors(unsigned int *c, unsigned int n, int pattern)
{
	unsigned int i;

	W(0x24040082);						/* v_lshlrev_b32 v2, 2, v0: the group's 256 threads */
	W(0x7e020200 | (pattern ? 0xff : 0x80));		/* v_mov_b32 v1, */
	if (pattern)
		W(WIPE_PATTERN);
	for (i = 0; i < 64; i++)
		W(0xd81a0000 | i << 10), W(0x00000102);		/* ds_write_b32 v2, v1 offset:i * 1024 */
	W(0xbf8c0000);						/* s_waitcnt 0 */
	for (i = 0; i < 256; i++) {
		W(0x7e000200 | i << 17 | (pattern ? 0xff : 0x80));	/* v_mov_b32 v<i>, */
		if (pattern)
			W(WIPE_PATTERN);
	}
	return (n);
}

/* the words of one shader; it takes less than 4096 bytes. FILL_* and READ_* are launched without any register set by the hardware but v0 */
static unsigned int
wipe_code(int what, unsigned int *c, const struct wipe_at *at)
{
	unsigned int n = 0, i;

	switch (what) {
	case WIPE_V:	/* a group of 4 waves with 256 registers each: one on each SIMD */
		W(0xbf8a0000), W(0x7e080300);			/* s_barrier: all four are here; v_mov_b32 v4, v0 */
		n = code_who(c, n, at);
		W(0x8e058204), W(0x7e020205);			/* s_lshl_b32 s5, s4, 2; v_mov_b32 v1, s5 */
		W(0xbefe0181);					/* s_mov_b64 exec, 1 */
		W(0xdc708100), W(0x00000201);			/* global_store_dword v1, v2, s[0:1] offset:256 */
		W(0xbf8c0000), W(0xbefe01c1);			/* s_waitcnt 0; s_mov_b64 exec, -1 */
		W(0x7e000304);					/* v_mov_b32 v0, v4 */
		n = code_vectors(c, n, 0);
		break;
	case WIPE_S:	/* two groups of 20 waves with 80 registers each */
		n = code_meet(c, n, at);
		/* fall through */
	case LOOSE_S:
		n = code_scalars(c, n, 0);
		for (i = 102; i < 108; i++)
			W(0xbe800080 | i << 16);		/* s_mov_b32 flat_scratch, xnack_mask, vcc, 0: the last six of the 80 by another name */
		W(0xbefc0080);					/* s_mov_b32 m0, 0 */
		for (i = 0; i < 4; i++)
			W(0x7e000280 | i << 17);		/* v_mov_b32 v<i>, 0: what the meeting left */
		break;
	case FILL_V:
		W(0xbf8a0000);
		n = code_vectors(c, n, 1);
		break;
	case FILL_S:
		n = code_meet(c, n, at);
		n = code_scalars(c, n, 1);
		break;
	case READ_V:
		W(0xbf8a0000), W(0x7e000280);			/* s_barrier; v_mov_b32 v0, 0: the hardware has set v0, so it can't be read */
		for (i = 1; i < 256; i++)
			W(0x7d9a0080 | i << 9), W(0x38000080);	/* v_cmp_ne_u32 vcc, 0, v<i>; v_addc_co_u32 v0, vcc, 0, v0, vcc */
		W(0xb8840904);					/* s_getreg_b32 s4, hwreg(HW_REG_HW_ID, 4, 2) */
		W(0xd28c0001), W(0x000100c1);			/* v_mbcnt_lo_u32_b32 v1, -1, 0 */
		W(0xd28d0001), W(0x000202c1);			/* v_mbcnt_hi_u32_b32 v1, -1, v1 */
		W(0xd2000001), W(0x04050c04);			/* v_lshl_or_b32 v1, s4, 6, v1 */
		W(0x24020282), W(0x7e060280);			/* v_lshlrev_b32 v1, 2, v1; v_mov_b32 v3, 0 */
		for (i = 0; i < 64; i++) {
			W(0xd86c0000 | i << 10), W(0x02000001);	/* ds_read_b32 v2, v1 offset:i * 1024 */
			W(0xbf8c0000);
			W(0x7d9a0480), W(0x38060680);		/* v_cmp_ne_u32 vcc, 0, v2; v_addc_co_u32 v3, vcc, 0, v3, vcc */
		}
		W(0xd2000003), W(0x04012103);			/* v_lshl_or_b32 v3, v3, 16, v0 */
		n = code_place(c, n, at->found_v, FOUND_UNIT);
		W(0xdc708000), W(0x00000301);			/* global_store_dword v1, v3, s[0:1] */
		W(0xbf8c0000);
		break;
	case READ_S:
		W(0xbefc0080);					/* s_mov_b32 m0, 0: counts, as no register of the 80 may be changed before it is read */
		for (i = 0; i < WIPE_SCALARS; i++)
			W(0xbf078000 | i), W(0x827c807c);	/* s_cmp_lg_u32 s<i>, 0; s_addc_u32 m0, m0, 0 */
		n = code_meet(c, n, at);
		W(0xbe85007c), W(0x7e060205);			/* s_mov_b32 s5, m0; v_mov_b32 v3, s5 */
		n = code_place(c, n, at->found_s, HERE_UNIT);
		W(0x7d940004), W(0xbefe016a);			/* v_cmp_eq_u32 vcc, s4, v0; s_mov_b64 exec, vcc */
		W(0xdc708000), W(0x00000301);			/* global_store_dword v1, v3, s[0:1] */
		W(0xbf8c0000);
		break;
	}
	W(0xbf810000);						/* s_endpgm */
	return (n);
}
#undef W
#endif
