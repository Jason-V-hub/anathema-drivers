/* host test, built by test_btm.sh: requests to move, good, broken and random. SPDX-License-Identifier: BSD-3-Clause */
#include <stdio.h>
#include <stdlib.h>
#include <vector>
#include "anx_btm.h"
typedef std::vector<uint8_t> V;
static int bad;
#define CHECK(c) do { if (!(c)) { printf("btm: line %d: %s\n", __LINE__, #c); bad++; } } while (0)
static const uint8_t own[6] = { 2, 1, 1, 1, 1, 1 }, B[6] = { 2, 2, 2, 2, 2, 2 }, C[6] = { 2, 3, 3, 3, 3, 3 };

static V ap(const uint8_t *b, int channel, int pref, int cls = 81)
{
	V v = { 52, (uint8_t)(pref < 0 ? 13 : 16) };
	v.insert(v.end(), b, b + 6);
	v.insert(v.end(), { 0, 0, 0, 0, (uint8_t)cls, (uint8_t)channel, 7 });
	if (pref >= 0)
		v.insert(v.end(), { 3, 1, (uint8_t)pref });
	return v;
}
static V req(uint8_t token, uint8_t mode, V tail = {}) { V v = { 10, 7, token, mode, 0, 0, 255 }; v.insert(v.end(), tail.begin(), tail.end()); return v; }
static V operator+(V a, const V &b) { a.insert(a.end(), b.begin(), b.end()); return a; }
/* a copy of exactly this size: one byte too far is seen */
static AnxBtm::Verdict ask(AnxBtm &m, const V &v, uint64_t now, bool alone = true)
{
	uint8_t *p = (uint8_t *)malloc(v.size() ? v.size() : 1);
	if (v.size())
		memcpy(p, v.data(), v.size());
	auto r = m.asked(p, v.size(), alone, own, now);
	free(p);
	return r;
}
static bool said(const AnxBtm &m, uint8_t token, uint8_t status) { return m.replyLen == (status ? 5 : 11) && m.reply[0] == 10 && m.reply[1] == 8 && m.reply[2] == token && m.reply[3] == status && !m.reply[4]; }

int main()
{
	{       /* a good one: look, move, answer with the target; then a pause */
		AnxBtm m;
		CHECK(ask(m, req(9, 3, ap(own, 1, 255) + ap(B, 11, 200) + ap(C, 6, 0)), 5) == AnxBtm::kLook);
		CHECK(m.n == 1 && m.list[0].channel == 11 && m.wanted(B) == 200 && !m.wanted(C) && !m.wanted(own) && m.abridged && !m.imminent);
		CHECK(ask(m, req(9, 1, ap(C, 6, 1)), 6) == AnxBtm::kIgnore && m.wanted(B) == 200);
		CHECK(ask(m, req(10, 1, ap(C, 6, 1)), 7) == AnxBtm::kRefuse && said(m, 10, 1) && m.waiting && m.wanted(B) == 200);
		m.found(B, 900);
		CHECK(said(m, 9, 0) && !memcmp(m.reply + 5, B, 6) && !m.waiting);
		CHECK(ask(m, req(11, 1, ap(B, 11, 1)), 50000) == AnxBtm::kRefuse && said(m, 11, 1));
		CHECK(ask(m, req(12, 1, ap(B, 11, 1)), 60900) == AnxBtm::kLook);
	}
	{       /* nothing heard: said so, and looked for again only later */
		AnxBtm m;
		CHECK(ask(m, req(1, 5, ap(B, 11, -1)), 0) == AnxBtm::kLook && m.wanted(B) == 1 && m.imminent && !m.abridged);
		m.nothing();
		CHECK(said(m, 1, 7));
		CHECK(ask(m, req(2, 1, ap(B, 11, -1)), 9999) == AnxBtm::kRefuse && said(m, 2, 1));
		CHECK(ask(m, req(3, 1, ap(B, 11, -1)), 10000) == AnxBtm::kLook);
		m.gone();
		CHECK(!m.waiting && !m.wanted(B));
	}
	{       /* what stands before the list */
		V end(12, 0xee), url = { 3, 'a', 'b', 'c' };
		AnxBtm a, b, c;
		CHECK(ask(a, req(1, 1 | 8 | 16, end + url + ap(B, 11, 5)), 0) == AnxBtm::kLook && a.wanted(B) == 5);
		CHECK(ask(b, req(2, 1 | 8, V(11, 0)), 0) == AnxBtm::kRefuse && said(b, 2, 1));
		CHECK(ask(c, req(3, 1 | 16, { 200, 1 }), 0) == AnxBtm::kRefuse && said(c, 3, 1));
	}
	{       /* refused at once, and answered: no list, an empty one, nobody but us, a list cut off, 6 GHz, a group address as target */
		const uint8_t group[6] = { 3, 0, 0, 0, 0, 1 };
		V cut = ap(B, 11, 5);
		cut.pop_back();
		struct { V v; uint8_t status; } t[] = { { req(4, 0), 1 }, { req(4, 0, ap(B, 11, 5)), 1 }, { req(4, 1), 7 }, { req(4, 1, ap(own, 11, 5)), 7 }, { req(4, 1, cut), 1 },
			{ req(4, 1, ap(B, 5, 5, 131)), 7 }, { req(4, 1, ap(group, 11, 5)), 7 }, { req(4, 1, ap(B, 0, 5)), 7 }, { req(4, 1, { 52, 3, 1, 2, 3 }), 7 }, { { 10, 7, 4 }, 1 } };
		for (auto &x : t) {
			AnxBtm m;
			CHECK(ask(m, x.v, 0) == AnxBtm::kRefuse && said(m, 4, x.status) && !m.waiting);
		}
	}
	{       /* no answer: to a group, another action, too short to have a token */
		AnxBtm m;
		CHECK(ask(m, req(1, 1, ap(B, 11, 5)), 0, false) == AnxBtm::kIgnore && !m.waiting);
		CHECK(ask(m, { 10, 6, 1, 1, 0, 0, 0 }, 0) == AnxBtm::kIgnore && ask(m, { 11, 7, 1, 1, 0, 0, 0 }, 0) == AnxBtm::kIgnore);
		CHECK(ask(m, {}, 0) == AnxBtm::kIgnore && ask(m, { 10, 7 }, 0) == AnxBtm::kIgnore && !m.replyLen);
	}
	{       /* a preference announced, but cut off: counts as none given, and nothing behind the frame is read */
		AnxBtm m;
		V v = ap(B, 11, 5);
		v[1] = 15;
		v.pop_back();
		CHECK(ask(m, req(1, 1, v), 0) == AnxBtm::kLook && m.wanted(B) == 1);
	}
	{       /* more than fit */
		AnxBtm m;
		V v;
		for (int i = 0; i < 40; i++) { uint8_t x[6] = { 2, 9, 9, 9, 9, (uint8_t)i }; v = v + ap(x, 1, 5); }
		CHECK(ask(m, req(1, 1, v), 0) == AnxBtm::kLook && m.n == AnxBtm::kMost);
	}
	{       /* an hour of forged ones, a new token each 100 ms: every one answered, a look at most every 10 s, a move once a minute */
		AnxBtm m;
		int looks = 0, moves = 0, answers = 0;
		for (int i = 0; i < 36000; i++) {
			m.replyLen = 0;
			auto r = ask(m, req((uint8_t)i, 5, ap(B, 11, 255)), 100u * i);
			looks += r == AnxBtm::kLook;
			if (r == AnxBtm::kLook) { m.found(B, 100u * i); moves++; }
			answers += m.replyLen != 0 && m.reply[2] == (uint8_t)i;
		}
		CHECK(answers == 36000 && moves == 60 && looks == 60);
	}
	srand(7);
	for (int i = 0; i < 400000; i++) {      /* random and damaged bytes */
		AnxBtm m;
		V v = req((uint8_t)rand(), (uint8_t)rand(), i & 1 ? V(12, 1) + ap(B, 11, 5) + ap(C, 1, 0) : V());
		for (int k = rand() % 40; !(i & 1) && k > 0; k--) v.push_back((uint8_t)rand());
		for (int k = rand() % 4; k > 0; k--) v[3 + rand() % (v.size() - 3)] = (uint8_t)rand();
		v.resize(3 + rand() % (v.size() - 2));
		auto r = ask(m, v, 0);
		CHECK(r != AnxBtm::kIgnore && m.waiting == (r == AnxBtm::kLook) && (r == AnxBtm::kLook ? m.n > 0 && m.n <= AnxBtm::kMost : m.replyLen == 5));
		if (bad > 9) break;
	}
	puts(bad ? "btm: FAILED" : "btm: ok");
	return bad != 0;
}
