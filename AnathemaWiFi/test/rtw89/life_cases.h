/*
 * What only this driver has of a silent access point (host test, LIFE=1 of test_wpa3): questions that go on, a card that reports nothing.
 *
 * Copyright (c) 2026 the Anathema project. SPDX-License-Identifier: BSD-3-Clause
 */
#pragma once
static unsigned long long lifeQuiet() { return rtw_sta_ap_quiet_ms(); }
static void lifeMiss() { evBeaconLoss(B0); }
#define LIFE_ASKS 3
#define LIFE_DEAD 6900, 7100
#define LIFE_DIED 5800, 7100
#include "../host/life_cases.h"

static void rtwLife()
{
	allLife();

	/* its beacons are back: nobody asks any more */
	quietLink("the beacons come back"); every(500, 9000, data); lasts(8000);
	T(joined() && saidStay() == 1, "not in the middle of it: %s", kitLastLog);
	rigBeacon(); lasts(1400);
	{ const unsigned n = asks(); every(500, 5000, data); lasts(5000); T(joined() && asks() == n, "%u more questions", asks() - n); }

	/* a frame that came before the card may have lost its channel says nothing */
	quietLink("a scan without an end", kPlain, 2, false);
	lasts(100); data(); lasts(20); B0->apLifeFrom = nowMs(); B0->post(EV_BEACON_MISS);
	leftIn(lasts(5000), 850, 1000, "the card is elsewhere"); T(asks() == 3, "%u questions", asks());

	/* a new link starts without a sign of life, and without questions left over */
	quietLink("a new link"); every(500, 9000, data); lasts(8000);
	T(joined() && B0->apAskAt, "nobody asks");
	leave(); T(!B0->apAskAt && !B0->apLifeFrom, "questions left over"); lifeGen++;
	AP.sent.clear(); T(go() == kWiFiOK && joined(), "no join: %s", kitLastLog);
	T(!B0->apAskAt, "questions from the link before");
	{ const uint64_t q = lifeQuiet(); T(q == ~0ull || q <= nowMs() - B0->sayAt + 30100, "the link before still counts (%llu ms)", (unsigned long long)q); }

	/* a card that reports nothing is not believed for ever; frames that prove nothing don't put that off, genuine ones do */
	quietLink("a silent card, forged frames", kPlain, 2, false);
	every(500, 60000, [] { AP.to(sealedData(AP.pn + 100), false); });
	{ const unsigned t = lasts(45000); leftIn(t, 5000, 32500, "forged"); }
	quietLink("a silent card, genuine frames", kPlain, 2, false);
	every(500, 45000, data); lasts(45000); T(joined() && !asks(), "%u questions on a good link", asks());
	leave(); run(20);
}
