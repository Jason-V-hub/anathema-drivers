/* SPDX-License-Identifier: MIT */
/* Which way an adapter goes: plain (AnathemaBTFirmware gives it its firmware and the service drives the adapter itself) or
 * virtual (AnathemaBTVirt drives it and shows macOS an adapter of its own). The one place for that choice: both drivers ask here in
 * their probe(), so exactly one of them takes an adapter. And, with one of each in the PC, which of them macOS gets to see.
 * No IOKit here: tools/btvirt/test_way.c plays the PC. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* the boot argument anbtvirt. An unknown value is off: a typing mistake must not change which driver runs */
enum btway_mode { BTWAY_OFF, BTWAY_ALL, BTWAY_AUTO };
static inline enum btway_mode btway_mode(uint32_t arg) { return arg == 1 ? BTWAY_ALL : arg == 2 ? BTWAY_AUTO : BTWAY_OFF; }

/* the boot argument anbtlook without a value: with the plain look the service takes ours for an adapter from outside and drops its pairings
 * at every change-over (2 of 2 settled ones, 2027-01-01); with this one they survived 5 of 5. Only `automatic` changes over by itself */
static inline uint32_t btway_look(enum btway_mode m) { return m == BTWAY_AUTO ? 0x98 : 0; }

/* by the driver that loads its firmware, which is the chip's family; the same rows for both drivers (ids.py) */
enum btway_family { BTWAY_UNTESTED, BTWAY_UNTOUCHED, BTWAY_INTEL, BTWAY_QUALCOMM, BTWAY_MEDIATEK, BTWAY_RUNS, BTWAY_REALTEK, BTWAY_FAMILIES };
enum btway_known { BTWAY_MEASURED, BTWAY_SIMULATED, BTWAY_UNKNOWN };    /* how it does the plain way */

/* `automatic` may say virtual only for a family that is known not to work plain. Nothing known: plain, the way with less in it */
static const struct btway_line { bool virt; enum btway_known known; const char *why; } btway_lines[BTWAY_FAMILIES] = {
	[BTWAY_UNTESTED]  = { false, BTWAY_UNKNOWN,   "no row of ours has seen one work; AnathemaBTVirt can't bring them up either" },
	[BTWAY_UNTOUCHED] = { false, BTWAY_UNKNOWN,   "CSR and Broadcom: on the service's own list, it drives them as they are" },
	[BTWAY_INTEL]     = { true,  BTWAY_MEASURED,  "AX200 and AX201: macOS finds no Bluetooth. The older ones share the firmware's ways and the refused commands" },
	[BTWAY_QUALCOMM]  = { true,  BTWAY_MEASURED,  "AR3012: Bluetooth stays Off. The row has only its kind" },
	[BTWAY_MEDIATEK]  = { false, BTWAY_UNKNOWN,   "the one Off on record came from a number the service has a loader for; not shown any more (btid.h)" },
	[BTWAY_RUNS]      = { false, BTWAY_UNKNOWN,   "made for Macs, runs without firmware from us" },
	[BTWAY_REALTEK]   = { false, BTWAY_MEASURED,  "UB500: On, pairs, types and plays the plain way" },
};

static inline enum btway_family btway_family(uint32_t vendor, bool untested, bool runs, bool qualcomm, bool mediatek)
{
	return untested ? BTWAY_UNTESTED : vendor == 0x0a12 || vendor == 0x0a5c ? BTWAY_UNTOUCHED : vendor == 0x8087 ? BTWAY_INTEL :
	    runs ? BTWAY_RUNS : qualcomm ? BTWAY_QUALCOMM : mediatek || vendor == 0x0e8d ? BTWAY_MEDIATEK : BTWAY_REALTEK;
}

/* true: AnathemaBTVirt's, false: AnathemaBTFirmware's. With `all` the untested rows belong to nobody, as ever */
static inline bool btway_virtual(enum btway_mode m, enum btway_family f) { return m == BTWAY_ALL || (m == BTWAY_AUTO && btway_lines[f].virt); }

/* One of each. macOS uses one adapter and pairs with that one only, so it gets to see one, and always the same: a plain one that
 * works comes first, whichever was there earlier. Otherwise a start of macOS would decide anew with which one the keyboard
 * is paired. Ours stays behind it, with its chip running, and comes when the plain one is gone for good */
enum btway_see { BTWAY_NONE, BTWAY_DEAD, BTWAY_COMING, BTWAY_READY };    /* the best plain one: none, one that answers nobody, not decided yet, works */
enum btway_next { BTWAY_STAY, BTWAY_SHOW, BTWAY_HIDE };
enum {
	BTWAY_GONE_MS = 10000,          /* as BTGONE_MS: a reset after the firmware, a quick replug, the bus after a sleep */
	BTWAY_COMING_MS = 30000,        /* firmware takes 1 to 6 s; longer is a chip without a file, or one that doesn't take it */
	BTWAY_START_MS = 5000,          /* at a start of macOS the built-in one may be found first: so long a stick has to appear. Our chip's firmware takes most of it anyway */
	BTWAY_LATE_MS = 20000,          /* launchd starts an ended service 10 s after its last start, and it opens what it finds within about 2 */
	BTWAY_LOOKS = 5,                /* about a second apart: a new device that no driver has looked at yet */
};
struct btway { uint64_t seen, from; bool asked, had, asleep, late; };   /* late: the service may have looked when a plain one was there */

/* did its chip answer, all in all? `told`: it said what it is; `silent`: and then nothing to a reset, for seconds. The service may still
 * have that one, where it's the only one. Next to ours it doesn't count: ours made room for it, and there was no Bluetooth (2027-01-01) */
static inline bool btway_answers(bool told, bool silent) { return told && !silent; }
/* does a plain one work? `busy`: AnathemaBTFirmware is at it; `answers`: its chip has answered commands, as the service's first ones;
 * `silent`: AnathemaBTFirmware waited for it for seconds, which needs no more looks: ours came while the dead one still had its number, and
 * the service took that one, twice (116 s without Bluetooth, 2027-01-01). `looks`: how often it was seen with neither. Nobody's word is taken for it: a dead stick must not take Bluetooth from a good adapter */
static inline enum btway_see btway_judge(bool busy, bool answers, bool silent, uint32_t looks)
{
	return busy ? BTWAY_COMING : answers ? BTWAY_READY : !silent && looks < BTWAY_LOOKS ? BTWAY_COMING : BTWAY_DEAD;
}

/* our adapter could be shown from now on */
static inline void btway_ask(struct btway *w, uint64_t now) { w->seen = w->from = now; w->asked = true; w->had = false; }
/* no USB while asleep, and after waking a plain one is given to macOS anew: both times count from there */
static inline void btway_sleep(struct btway *w, bool down, uint64_t now) { w->asleep = down; w->seen = w->from = now; }

/* asked about once a second while the real adapter of ours is there. `able`: its chip runs; `shown`: macOS sees ours; `taken`: and the
 * service has it open. The service takes an adapter only while it starts. One that started just when a dying stick was back for a moment
 * has that one, and nothing tells it about ours: Bluetooth stayed off until the stick was pulled (2027-01-01). So ours leaves once and
 * comes again, which ends such a service. Once for each plain one that came or went, never with the built-in one alone */
static inline enum btway_next btway_next(struct btway *w, uint64_t now, bool able, bool shown, bool taken, enum btway_see see)
{
	if (w->asleep)
		return BTWAY_STAY;
	if (shown) {
		if (see == BTWAY_COMING) {
			w->seen = now;
			w->late = true;
		}
		if (see != BTWAY_READY) {
			if (!w->late || now - w->seen < BTWAY_LATE_MS)
				return BTWAY_STAY;
			w->late = false;
			if (taken)
				return BTWAY_STAY;
			btway_ask(w, now);
			return BTWAY_HIDE;
		}
		btway_ask(w, now);
		w->had = true;
		return BTWAY_HIDE;
	}
	if (!w->asked)
		btway_ask(w, now);
	if (see >= BTWAY_COMING) {
		w->seen = now;
		w->had = true;
	}
	if (see == BTWAY_READY)
		w->from = now;
	bool go = see == BTWAY_NONE ? now - w->seen >= (w->had ? BTWAY_GONE_MS : BTWAY_START_MS) : see == BTWAY_DEAD ? now - w->from >= BTWAY_START_MS :
	    see == BTWAY_COMING && now - w->from >= BTWAY_COMING_MS;
	if (go && able) {
		w->asked = false;
		w->late = w->had;
		w->seen = now;
	}
	return go && able ? BTWAY_SHOW : BTWAY_STAY;
}
