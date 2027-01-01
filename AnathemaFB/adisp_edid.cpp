// SPDX-License-Identifier: MIT
// adisp_edid.cpp: see adisp_edid.h. The order of the writes is AMD's: dce_aux.c (acquire_engine, submit_channel_request, read_channel_reply,
// release_engine) and dce_i2c_hw.c, hw_ddc.c for the data lines; register numbers and bits are dcn_2_1_0_offset.h's and dcn_2_1_0_sh_mask.h's.
// Copyright 2012-15, 2018, 2019 Advanced Micro Devices, Inc. (MIT, each file's own header).
#include "adisp_edid.h"

// edid.cpp's; hw.h would bring all of IOKit along
bool edidValid(const uint8_t *e);
uint32_t edidModes(const uint8_t *e, uint32_t len, FBMode *out, uint32_t max, FBMode *preferred);

enum : uint32_t {
	// one AUX block for each channel, kAux apart
	kAux = 0x1c, kControl = 0x1f50, kSwControl = 0x1f51, kArb = 0x1f52, kInt = 0x1f53, kStatus = 0x1f54, kData = 0x1f56,
	kEn = 1, kReset = 0x10, kResetDone = 0x20, kGo = 1, kOwner = 0xc, kOwnerSw = 4, kOwnerFw = 8, kWant = 0x10000, kDone = 0x20000, kAck = 2,
	kSwDone = 1, kTimeout = 0x80, kUnplugged = 0x200, kCount = 0x1f000000,
	// everything that says the bytes are not what the screen sent: overflow, partial byte, not AUX, too short, bad stop, sync, start, receive
	kGarbled = 0x100 | 0x400 | 0x800 | 0x1000 | 0x4000 | 0x20000 | 0x40000 | 0x80000 | 0x100000 | 0x400000 | 0x800000,
	kRead = 1, kHold = 0x80000000u, kIndex = 0x1f0000,
	// the transmitters
	kDig = 0x100, kFe = 0x2068, kBe = 0x20af, kBeEn = 0x20b0,
	// the pads, one set for each channel
	kPad = 0x28d0, kPadAux = 0x10000, kPadPower = 0x1010, kPadI2c = 0x291d, kPadRx = 0x28ff,
	// the data lines: one engine for all
	kI2c = 0x1e98, kI2cArb = 0x1e99, kI2cStatus = 0x1e9b, kI2cHw = 0x1e9c, kI2cSpeed = 0x1ea2, kI2cSetup = 0x1ea3, kI2cPart = 0x1eae, kI2cData = 0x1eb2,
	kI2cGo = 1, kI2cSoftReset = 2, kI2cClear = 8, kI2cLine = 0x700, kI2cParts = 0x300000, kI2cWant = 0x100000, kI2cDone = 0x200000, kI2cQueued = 0x10,
	kI2cBad = 0x10 | 0x20 | 0x40 | 0x80, kI2cNack = 0x100, kI2cEnable = 0x40,
};
enum { kLines = 5, kBudgetUs = 300000, kTries = 3 };
enum : uint8_t { kSegment = 0x30, kEdidAt = 0x50, kI2cWrite = 0x00, kI2cRead = 0x10, kMore = 0x40 };

struct Talk {
	ADisp *d;
	uint64_t (*nowUs)(void *);
	uint64_t start;
	uint32_t spent;           // us waited: ends it where the clock stands still
	bool gone;
};
static uint32_t get(Talk *t, uint32_t r)
{
	const uint32_t v = t->d->io.rd(t->d->io.ctx, t->d->base + r);
	if (v == 0xffffffffu) t->gone = true;           // none of these registers has all bits
	return v;
}
// after the card is gone nothing is written any more: what comes back from it is no register's value
static void put(Talk *t, uint32_t r, uint32_t v) { if (!t->gone) t->d->io.wr(t->d->io.ctx, t->d->base + r, v); }
static void change(Talk *t, uint32_t r, uint32_t mask, uint32_t v) { const uint32_t was = get(t, r); put(t, r, (was & ~mask) | v); }
static bool late(Talk *t) { return t->gone || t->spent >= kBudgetUs || t->nowUs(t->d->io.ctx) - t->start >= kBudgetUs; }
static void rest(Talk *t, uint32_t us) { t->d->io.delay(t->d->io.ctx, us); t->spent += us; }
static ADEdidWhy ended(Talk *t) { return t->gone ? kADEdidGone : kADEdidLate; }

// ---- AUX

static ADEdidWhy take(Talk *t, uint32_t a)
{
	for (int i = 0; i < 10; i++) {
		if ((get(t, kArb + a) & kOwner) != kOwnerFw) {
			const uint32_t c = get(t, kControl + a);
			if (!(c & kEn)) {
				put(t, kControl + a, c | kEn | kReset);
				for (int k = 0; k < 11 && !(get(t, kControl + a) & kResetDone); k++) rest(t, 1);
				put(t, kControl + a, (c | kEn) & ~kReset);
				for (int k = 0; k < 11 && (get(t, kControl + a) & kResetDone); k++) rest(t, 1);
			}
			change(t, kArb + a, kWant | kDone, kWant);
			if ((get(t, kArb + a) & kOwner) == kOwnerSw) return t->gone ? kADEdidGone : kADEdidOk;
			change(t, kArb + a, kWant | kDone, kDone);
		}
		if (late(t)) return ended(t);
		rest(t, 1000);
	}
	return kADEdidBusy;
}

// one request. *got: bytes that came back; *again: it may be asked once more
static ADEdidWhy ask(Talk *t, uint32_t a, uint8_t cmd, uint8_t addr, const uint8_t *say, uint8_t *in, uint32_t n, uint32_t *got, bool *again)
{
	*got = 0; *again = false;
	ADEdidWhy w = take(t, a);
	if (w) return w;
	change(t, kInt + a, kAck, kAck);
	for (int i = 0; i < 100 && (get(t, kStatus + a) & kSwDone) && !late(t); i++) rest(t, 10);
	change(t, kSwControl + a, 0x1f00f0, (3 + !!n + (say ? n : 0)) << 16);
	uint32_t v = get(t, kData + a) & ~(kIndex | kRead | 0xff00);
	put(t, kData + a, v |= kHold | (uint32_t)cmd << 8);
	v &= ~(kHold | 0xff00);
	put(t, kData + a, v);
	put(t, kData + a, v | (uint32_t)addr << 8);
	if (n) put(t, kData + a, v | (n - 1) << 8);
	for (uint32_t i = 0; say && i < n; i++) put(t, kData + a, v | (uint32_t)say[i] << 8);
	change(t, kSwControl + a, kGo, kGo);
	uint32_t s = 0;
	for (int i = 0; i < 500 && !((s = get(t, kStatus + a)) & kSwDone) && !late(t); i++) rest(t, 10);
	const uint32_t count = (s & kCount) >> 24;
	w = kADEdidNoAnswer;
	if (t->gone) return kADEdidGone;
	if (!(s & kSwDone) || (s & (kTimeout | kGarbled))) *again = true;
	else if (s & kUnplugged || !count) *again = !(s & kUnplugged);
	else {
		change(t, kData + a, kIndex, 0);
		change(t, kData + a, kHold, kHold);
		change(t, kData + a, kRead, kRead);
		const uint32_t reply = (get(t, kData + a) >> 12) & 0xf;
		if (reply == 0 && count - 1 <= (say ? 0 : n)) {
			for (uint32_t i = 0; i + 1 < count; i++) in[i] = (uint8_t)(get(t, kData + a) >> 8);
			*got = count - 1;
			w = t->gone ? kADEdidGone : kADEdidOk;
		} else *again = (reply & 3) == 2 || (reply & 12) == 8 || reply == 0;       // "later", by the channel or by the screen's I2C; or more than asked for
	}
	change(t, kArb + a, kWant | kDone, kDone);
	return w;
}

static ADEdidWhy insist(Talk *t, uint32_t a, uint8_t cmd, uint8_t addr, const uint8_t *say, uint8_t *in, uint32_t n, uint32_t *got)
{
	ADEdidWhy w = kADEdidNoAnswer;
	bool again = true;
	for (int i = 0; i < 7 && again; i++) {
		if (late(t)) return ended(t);
		if (i) rest(t, 1000);
		w = ask(t, a, cmd, addr, say, in, n, got, &again);
	}
	return w;
}

static ADEdidWhy auxBlock(Talk *t, uint32_t a, uint32_t n, uint8_t *out)
{
	const uint8_t segment = (uint8_t)(n / 2), at = (uint8_t)(n % 2 * 128);
	uint32_t got, have = 0;
	ADEdidWhy w = n > 1 ? insist(t, a, kI2cWrite | kMore, kSegment, &segment, nullptr, 1, &got) : kADEdidOk;
	if (!w) w = insist(t, a, kI2cWrite | kMore, kEdidAt, &at, nullptr, 1, &got);
	// a screen may send less than it was asked for, and goes on where it stopped
	for (int i = 0, none = 0; !w && have < 128 && i < 140; i++) {
		const uint32_t want = 128 - have < 16 ? 128 - have : 16;
		w = insist(t, a, kI2cRead | (have + want < 128 ? kMore : 0), kEdidAt, nullptr, out + have, want, &got);
		if (!w && !got && ++none > 3) w = kADEdidNoAnswer;
		have += got;
	}
	if (!w && have < 128) w = kADEdidNoAnswer;
	if (w && w != kADEdidGone) {            // let go of the screen's I2C: a request without bytes, and without "more"
		bool again;
		ask(t, a, kI2cRead, kEdidAt, nullptr, nullptr, 0, &got, &again);
	}
	return w;
}

// ---- the data lines

static void slow(Talk *t, uint32_t line, uint32_t khz)
{
	// 48 MHz crystal halved: what MICROSECOND_TIME_BASE_DIV says on every DCN 2.1 (0x00120230)
	put(t, kI2cSpeed + 2 * line, (48000 / 2 / khz) << 16 | (khz > 50 ? 2u : 1u) << 8 | 2);
}

static ADEdidWhy i2cBlock(Talk *t, uint32_t line, uint32_t n, uint8_t *out)
{
	const uint8_t part[3][2] = {{kSegment << 1, (uint8_t)(n / 2)}, {kEdidAt << 1, (uint8_t)(n % 2 * 128)}, {kEdidAt << 1 | 1, 0}};
	const uint32_t first = n > 1 ? 0 : 1, setup = kI2cSetup + 2 * line;
	if ((get(t, kI2cHw + line) & 3) == 2 || (get(t, kI2cArb) & kOwner) == kOwnerFw) return t->gone ? kADEdidGone : kADEdidBusy;
	change(t, kI2cArb, kI2cWant | kI2cDone, kI2cWant);
	slow(t, line, 100);
	change(t, kI2c, kI2cClear | kI2cParts | kI2cLine | kI2cGo | kI2cSoftReset, kI2cClear | line << 8);
	change(t, setup, 0xff000000 | 4 | kI2cEnable, 3u << 24 | 4 | kI2cEnable);
	change(t, kI2cArb, kI2cQueued | kI2cDone, kI2cWant);
	uint32_t sent = 0;
	for (uint32_t i = first; i < 3; i++) {
		const bool last = i == 2;
		put(t, kI2cPart + i - first, 0x100 | 0x1000 | (last ? 1 : 0) | (last ? 128u : 1u) << 16 | (last ? 0x2000 : 0));
		put(t, kI2cData, (uint32_t)part[i][0] << 8 | (i == first ? 0x80000000u : 0)); sent++;
		if (!last) { put(t, kI2cData, (uint32_t)part[i][1] << 8); sent++; }
	}
	change(t, kI2c, kI2cClear, kI2cClear);
	change(t, setup, 0x00ffff83, 0);
	change(t, kI2c, kI2cGo | kI2cParts | kI2cClear, (2 - first) << 20);
	change(t, kI2c, kI2cGo, kI2cGo);
	uint32_t s = 0;
	bool busy = true;
	for (int i = 0, seen = 0; i < 500 && seen < 2 && !late(t); i++) {
		rest(t, 100);
		s = get(t, kI2cStatus);
		busy = (s & 3) == 1;
		seen = busy ? 0 : seen + 1;
	}
	ADEdidWhy w = (s & (kI2cNack | kI2cBad)) || busy ? kADEdidNoAnswer : kADEdidOk;
	if (!w) {
		put(t, kI2cData, sent << 16 | 0x80000001u);
		for (uint32_t i = 0; i < 128; i++) out[i] = (uint8_t)(get(t, kI2cData) >> 8);
	}
	change(t, kI2c, kI2cSoftReset | kI2cClear | kI2cGo, kI2cClear | (busy ? kI2cSoftReset : 0u));
	change(t, setup, kI2cEnable, 0);
	slow(t, line, 5);
	change(t, kI2cArb, kI2cWant | kI2cDone, kI2cDone);
	return t->gone ? kADEdidGone : w;
}

// ---- both

// block 0 has a start of its own; a screen that lost the number sends that one again
static bool sound(const uint8_t *b, uint32_t n)
{
	uint8_t sum = 0, any = 0;
	for (uint32_t i = 0; i < 128; i++) { sum = (uint8_t)(sum + b[i]); any |= b[i]; }
	return !n ? edidValid(b) : !sum && any && !edidValid(b);
}

static ADEdidWhy whole(Talk *t, bool aux, uint32_t line, uint8_t *out, uint32_t *len)
{
	*len = 0;
	for (uint32_t n = 0, blocks = 1; n < blocks; n++) {
		ADEdidWhy w = kADEdidNoAnswer;
		for (int i = 0; i < kTries; i++) {
			w = aux ? auxBlock(t, kAux * line, n, out + 128 * n) : i2cBlock(t, line, n, out + 128 * n);
			if (!w && !sound(out + 128 * n, n)) w = kADEdidBroken;
			if (!w || late(t)) break;
			if (w == kADEdidNoAnswer && !n && i) break;     // nobody there: don't spend the others' time
		}
		if (t->gone) return kADEdidGone;
		if (w) return n ? kADEdidOk : late(t) ? kADEdidLate : w;       // the first block alone has the size, the name and the panel's own mode
		*len = 128 * (n + 1);
		if (!n) blocks = 1u + (out[126] < 3 ? out[126] : 3);
	}
	return kADEdidOk;
}

// can this screen show the firmware's picture in its own timing?
static bool fits(const uint8_t *e, uint32_t len, const FBMode &m, FBMode *list)
{
	FBMode pref = {};
	const uint32_t n = edidModes(e, len, list, FB_MAX_MODES, &pref);
	if (pref.hActive == m.hActive && pref.vActive == m.vActive) return true;
	for (uint32_t i = 0; i < n; i++) if (list[i].hActive == m.hActive && list[i].vActive == m.vActive) return true;
	return false;
}

// the transmitter that is on and gets its picture from our pipe; *dp: it speaks DisplayPort
static int findPort(Talk *t, bool *dp)
{
	for (int b = 0; b < kLines; b++) {
		if (!(get(t, kBeEn + kDig * b) & 1)) continue;
		const uint32_t be = get(t, kBe + kDig * b), mode = (be >> 16) & 7;
		for (int f = 0; f < kLines; f++)
			if ((be >> 8) & (1u << f) && (int)(get(t, kFe + kDig * f) & 7) == t->d->pipe) { *dp = mode == 0 || mode == 5; return t->gone ? -1 : b; }
	}
	return -1;
}

ADEdidWhy adEdid(ADisp *d, uint64_t (*nowUs)(void *), FBMode *room, uint8_t out[kADEdidMax], ADEdid *e)
{
	*e = {kADEdidNoAnswer, 0, -1, -1, true};
	if (!d->taken || d->dead) return e->why = kADEdidGone;
	Talk t = {d, nowUs, nowUs(d->io.ctx), 0, false};
	bool dp = true;
	e->port = findPort(&t, &dp);
	if (t.gone) return e->why = kADEdidGone;
	// Without the transmitter nobody can tell whose EDID it would be
	if (e->port < 0) return e->why;
	e->aux = dp;
	uint8_t buf[2][kADEdidMax];
	uint32_t found = 0;
	// The channel mostly has the transmitter's number. Where a board wired it otherwise, the one other screen that fits is it; two that fit: neither
	for (int i = 0; i < kLines && found < 2; i++) {
		const int line = i == 0 ? e->port : i <= e->port ? i - 1 : i;
		const uint32_t pad = get(&t, kPad + 4 * line), i2c = get(&t, kPadI2c), rx = get(&t, kPadRx);
		const bool isAux = pad & kPadAux;
		if (t.gone) return e->why = kADEdidGone;
		if (dp != isAux) continue;              // the firmware set the pads of the screen it lit
		uint8_t *to = buf[found];
		uint32_t len = 0;
		const uint32_t ctl = dp ? get(&t, kControl + kAux * line) : 0;
		if (!dp) {
			if ((pad & kPadPower) != kPadPower) { put(&t, kPad + 4 * line, pad | kPadPower); rest(&t, 3000); }
			put(&t, kPadI2c, i2c | 0x1000u << line);
			put(&t, kPadRx, (rx & ~(0xc00u << 2 * line)) | 0x400u << 2 * line);
		}
		const ADEdidWhy w = whole(&t, dp, (uint32_t)line, to, &len);
		if (dp) { if (!(ctl & kEn)) put(&t, kControl + kAux * line, ctl); }
		else { put(&t, kPadRx, rx); put(&t, kPadI2c, i2c); put(&t, kPad + 4 * line, pad); }
		if (t.gone) return e->why = kADEdidGone;
		if (!w && fits(to, len, d->mode, room)) {
			e->len = len; e->line = line; found++;
			if (!i) break;
		} else if (!found && (i == 0 || e->why == kADEdidNoAnswer)) e->why = w ? w : kADEdidOther;
		if (late(&t)) { if (i) found = 0; e->why = kADEdidLate; break; }       // not all were asked: no choice
	}
	if (found != 1) { e->len = 0; e->line = -1; return e->why == kADEdidOk || found ? e->why = kADEdidOther : e->why; }
	for (uint32_t i = 0; i < kADEdidMax; i++) out[i] = i < e->len ? buf[0][i] : 0;
	return e->why = kADEdidOk;
}
