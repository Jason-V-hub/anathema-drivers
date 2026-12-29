/*
 * The Intel driver's firmware says that it misses the access point's beacons (host test): a short silence is no lost link, a dead
 * access point still is one, after a fixed time. The cards and the access point of test_pmf_drv.cpp.
 *
 * Copyright (c) 2026 the Anathema project. SPDX-License-Identifier: BSD-3-Clause
 */
#define PMF_RIG_ONLY
#include "test_pmf_drv.cpp"

static uint64_t from, over;             /* the access point says nothing from ... to; over: when the link went */
static unsigned asked, wrong;
static unsigned firstReport;            /* ms */
static bool answers;                    /* it sends no beacons that we hear, but answers */
static Ap *AP;

static bool there() { return nowMs() < from || nowMs() >= over; }
static void probe(uint8_t sub)          /* a beacon or the answer to a probe request */
{
	Bytes f = B({ sub, 0, 0, 0 }) + Bytes((const char *)kUs, 6) + Bytes((const char *)kAp, 6) + Bytes((const char *)kAp, 6) + Bytes(2, 0);
	f += Bytes(8, 1) + B({ 100, 0, 0x11, 0, 0, 3, 'n', 'e', 't', 3, 1, 6 });
	AP->rx(f);
}
static void beacons() { if (there()) probe(0x80); AP->in(100, beacons); }
/* as the firmware does it: from the 20th on, every beacon that does not come is reported */
static void reports()
{
	if (AP->b->linkState == kLinkUp && nowMs() - from >= firstReport && !there()) {
		uint8_t p[4 + 28] = { MISSED_BEACONS_NOTIFICATION, LEGACY_GROUP, 0, 0x80 };
		p[4 + 4] = p[4 + 8] = (uint8_t)((nowMs() - from) / 100);
		AP->b->wl->closeGate(); AP->b->handlePacket(p, sizeof p); AP->b->wl->openGate();
	}
	AP->in(100, reports);
}
/* the link after a silence of MS; how long until it went, or 0 */
static uint64_t quiet(const FakeCard &c, unsigned ms, bool answer, unsigned watch, unsigned report = 2000)
{
	Ap a(c, kPlain, -1);
	AP = &a; asked = wrong = 0; answers = answer; firstReport = report;
	from = over = ~0ull;
	T(a.join() == kWiFiOK, "join");
	a.first = [](uint8_t sub, const uint8_t *q, uint32_t n) {
		if (sub != 0x40) return false;
		asked++;
		if (n < 5 || memcmp(q, "\0\3net", 5)) wrong++;
		if (there() || answers) AP->in(2, [] { probe(0x50); });
		return true;
	};
	from = nowMs(); over = from + ms;
	uint64_t gone = 0;
	std::function<void()> look = [&] { if (!gone && a.b->linkState != kLinkUp) gone = nowMs() - from; a.in(10, look); };
	kitAllLog[0] = 0;
	beacons(); reports(); look();
	a.run(watch);
	T(!wrong, "%u probe requests without the network's name", wrong);
	T(!a.count(0xc0), "a farewell to an access point that is not heard");
	return gone;
}

int main(int argc, char **argv)
{
	kitQuiet = !getenv("LOUD");
	for (auto &c : cardList(argc > 1 ? argv[1] : nullptr)) {
		card = c.name;
		uint64_t g = quiet(c, 1500, false, 2500);
		T(!g && !asked, "1.5 s of silence: link gone after %llu ms, %u questions", (unsigned long long)g, asked);
		g = quiet(c, 2600, false, 6000);
		T(!g && asked >= 1 && asked <= 4, "2.6 s of silence: link gone after %llu ms, %u questions", (unsigned long long)g, asked);
		g = quiet(c, 60000, false, 6000);
		T(g >= 3900 && g <= 4300, "an access point that is off: link gone after %llu ms", (unsigned long long)g);
		T(asked >= 4 && asked <= 8, "an access point that is off: %u questions", asked);
		g = quiet(c, 5400, false, 7000, 5000);
		T(!g && asked, "it is asked 5 s late (a scan): link gone after %llu ms, %u questions", (unsigned long long)g, asked);
		g = quiet(c, 60000, true, 9500);
		T(!g && asked <= 27, "it answers, but its beacons are not heard: link gone after %llu ms, %u questions", (unsigned long long)g, asked);
	}
	printf("test_ask_iwl: %s\n", bad ? "FAILED" : "ok");
	return bad != 0;
}
