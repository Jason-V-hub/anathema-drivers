/* SPDX-License-Identifier: MIT */
/* The pretend Cezanne's second output: the socket. Rules and their sources are in MODEL.md, "The second output". No timers, as in cez_dcn.c.
 * HPD2 in AMD's registers counts from 0: it is the third sensor, "HPD3" in the names of the pins and interrupts. */
#include "cez_int.h"

#ifdef CEZ_MUTANTS
#include "cez_dcn_mutants.h"
#define M(x) (cez_mutant == MUT_##x)
#else
#define M(x) 0
#endif

#define EN 0x10000000u			/* DC_HPD_EN */
#define CONTROL_BITS 0x13ff1fffu	/* connection timer, RX interrupt timer, enable */
#define FILTER_BITS 0x0ff000ffu		/* connect and disconnect delay */
#define ACK 1u
#define POLARITY 0x100u
#define INT_EN 0x01010000u		/* DC_HPD_INT_EN, DC_HPD_RX_INT_EN */
#define INT_BITS 0x01110101u
#define HIT 1u
#define SENSE 2u
#define DELAYED 0x10u
#define PIN 0x10000u			/* DC_GPIO_HPD3_Y */

/* the pin at phase k after the last hand on the plug: each break is one phase as it will be and one the other way round, then it stays */
static int
level(const struct dcn *d, uint64_t k)
{
	return (k >= d->hpd_phases || k % 2 == 0 ? d->hpd_in : !d->hpd_in);
}

static uint64_t
phase(const struct dcn *d, uint64_t now)
{
	uint64_t k = d->hpd_phases ? (now - d->hpd_t) / d->hpd_len : 0;

	return (k < d->hpd_phases ? k : d->hpd_phases);
}

/* the filter behind the sensor, up to now: it follows a level that has stood long enough (link_hpd.c, hw_hpd.c: delays in steps of 10 ms) */
static void
advance(struct cez *c, uint64_t now)
{
	struct dcn *d = &c->dcn;
	uint32_t f = c->r[DCN_HPD2_DC_HPD_TOGGLE_FILT_CNTL];
	uint64_t last = phase(d, now), from, to, wait;
	int v;

	if (!(c->r[DCN_HPD2_DC_HPD_CONTROL] & EN)) {
		d->hpd_done = last;
		return;
	}
	for (;; d->hpd_done++) {
		v = level(d, d->hpd_done);
		from = d->hpd_t + d->hpd_done * d->hpd_len;
		if (from < d->hpd_on)
			from = d->hpd_on;
		to = d->hpd_done < last ? d->hpd_t + (d->hpd_done + 1) * d->hpd_len : now;
		wait = (v ? f & 0xff : f >> 20 & 0xff) * 10000000ull;
		if (v != d->hpd_seen && to >= from && (to - from >= wait || M(HPD_NO_FILTER))) {
			d->hpd_seen = v;
			if (v == ((c->r[DCN_HPD2_DC_HPD_INT_CONTROL] & POLARITY) != 0))
				c->r[DCN_HPD2_DC_HPD_INT_STATUS] |= HIT;
		}
		if (d->hpd_done >= last)
			return;
	}
}

/* a hand on the plug; the pin's level belongs to the world outside and stays through a restart */
void
cez_hpd_hand(struct cez *c)
{
	struct dcn *d = &c->dcn;
	uint64_t now = c->op.now_ns(c->ctx);

	advance(c, now);
	d->hpd_in = d->set[P_HPD] != 0;
	d->hpd_phases = 2 * (uint64_t)d->set[P_HPDBOUNCE];
	d->hpd_len = (uint64_t)(d->set[P_HPDBOUNCEMS] ? d->set[P_HPDBOUNCEMS] : 5) * 1000000;
	d->hpd_t = now;
	d->hpd_done = 0;
}

/* as the chip starts. Neither AMD's headers nor its driver say what the sensor's registers hold then, nor has anybody read them: hpdstart= */
void
cez_out_start(struct cez *c)
{
	static const uint32_t start[] = { 0, EN, EN | 0xfa << 16 | 0x9c4 };	/* the last: what AMD's older evergreen.c writes */
	struct dcn *d = &c->dcn;

	c->r[DCN_HPD2_DC_HPD_CONTROL] = start[d->set[P_HPDSTART]];
	d->hpd_seen = 0;
	d->hpd_on = c->op.now_ns(c->ctx);
	d->hpd_done = phase(d, d->hpd_on);
}

/* 1: the register is this file's, *v is the answer */
int
cez_out_read(struct cez *c, uint32_t reg, uint32_t *v)
{
	struct dcn *d = &c->dcn;
	uint64_t now = c->op.now_ns(c->ctx);
	int pin = level(d, phase(d, now));

	if (reg == DCN_DC_GPIO_HPD_Y) {
		*v = (c->r[reg] & ~PIN) | (pin ? PIN : 0);
		return (1);
	}
	if (reg < DCN_HPD2_DC_HPD_INT_STATUS || reg > DCN_HPD2_DC_HPD_TOGGLE_FILT_CNTL)
		return (0);
	advance(c, now);
	*v = c->r[reg];
	if (reg == DCN_HPD2_DC_HPD_INT_STATUS) {
		d->hpd_reads++;
		if ((c->r[DCN_HPD2_DC_HPD_CONTROL] & EN) || M(HPD_ALWAYS_ON))
			*v |= (pin ? SENSE : 0) | (d->hpd_seen ? DELAYED : 0);
	}
	if (d->set[P_HPDONES])
		*v = 0xffffffff;
	return (1);
}

/* 1 taken, 0 refused (complained about), -1 not this file's */
int
cez_out_write(struct cez *c, uint32_t reg, uint32_t v)
{
	struct dcn *d = &c->dcn;
	uint64_t now = c->op.now_ns(c->ctx);
	uint32_t old, bits;

	switch (reg) {
	case DCN_HPD2_DC_HPD_CONTROL:
		bits = CONTROL_BITS;
		break;
	case DCN_HPD2_DC_HPD_TOGGLE_FILT_CNTL:
		bits = FILTER_BITS;
		break;
	case DCN_HPD2_DC_HPD_INT_CONTROL:
		bits = INT_BITS;
		break;
	default:
		return (-1);
	}
	if ((v & ~bits) != 0 && !M(HPD_ANY_BIT)) {
		cez_err(c, "%s = %#x: bits the register does not have", cez_reg_name(reg), v);
		return (0);
	}
	if (reg == DCN_HPD2_DC_HPD_INT_CONTROL && (v & INT_EN)) {
		cez_err(c, "%s = %#x: the model sends no interrupt for the plug", cez_reg_name(reg), v);
		return (0);
	}
	if (d->set[P_HPDDEAF])
		return (1);
	advance(c, now);
	old = c->r[reg];
	c->r[reg] = v;
	if (reg == DCN_HPD2_DC_HPD_INT_CONTROL) {
		c->r[reg] = v & POLARITY;	/* the acknowledge bits do their work once and read 0 */
		if ((v & ACK) && !M(HPD_ACK_DEAD))
			c->r[DCN_HPD2_DC_HPD_INT_STATUS] &= ~HIT;
	} else if (reg == DCN_HPD2_DC_HPD_CONTROL && ((v ^ old) & EN)) {
		d->hpd_seen = 0;
		d->hpd_on = now;
	}
	return (1);
}
