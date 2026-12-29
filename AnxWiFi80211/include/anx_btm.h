/*
 * 802.11v BSS transition: the access point asks us to move to another one of its network. Reads the request, says what to
 * listen for, and makes the answer, which every request to us alone gets.
 *   - Without protected management frames anybody can forge a request (wpa_supplicant believes it all the same, and so do we):
 *     so it never decides more than WHEN we look. Where to is decided by what we hear: the same name and protection.
 *   - One look in kLookMs and one move in kMoveMs, whoever asks and however often; the others are refused, not left waiting.
 * Plain C++ without the kernel: test/test_btm.sh runs it on the host. Work loop only: no lock.
 *
 * Copyright (c) 2026 the Anathema project. SPDX-License-Identifier: BSD-3-Clause
 */
#ifndef ANX_BTM_H
#define ANX_BTM_H
#include <stdint.h>
#include <string.h>

struct AnxBtm {
	enum : uint8_t { kWnm = 10, kRequest = 7, kResponse = 8 };
	enum : uint8_t { kList = 1, kAbridged = 2, kImminent = 4, kTermination = 8, kUrl = 16 };       /* request mode */
	enum : uint8_t { kAccept = 0, kUnspecified = 1, kNoCandidate = 7 };                             /* status */
	enum : uint32_t { kLookMs = 10000, kMoveMs = 60000 };
	enum { kMost = 16, kAnswerMax = 11 };
	enum Verdict { kIgnore, kRefuse, kLook };       /* kRefuse: send answer() now; kLook: scan, then found() or nothing() */

	struct Candidate { uint8_t bssid[6]; uint8_t channel; uint8_t preference; };
	Candidate list[kMost] = {};
	int n = 0;
	bool abridged = false;          /* whoever is not in the list is not wanted */
	bool imminent = false;          /* it will throw us out */
	bool waiting = false;           /* a look is running */
	uint8_t token = 0;
	uint8_t reply[kAnswerMax] = {};
	int replyLen = 0;
	bool looked = false, moved = false;
	uint64_t lookedMs = 0, movedMs = 0;

	/* BODY: the action frame behind its header. ALONE: sent to us, not to a group */
	Verdict asked(const uint8_t *body, size_t len, bool alone, const uint8_t own[6], uint64_t now)
	{
		if (len < 3 || body[0] != kWnm || body[1] != kRequest || !alone)
			return kIgnore;
		if (waiting) {          /* the look that runs answers the first one; a repeat of that needs nothing more */
			if (body[2] == token)
				return kIgnore;
			const uint8_t first = token;
			token = body[2];
			answer(kUnspecified);
			token = first;
			waiting = true;
			return kRefuse;
		}
		token = body[2];
		n = 0;
		if (!read(body + 3, len - 3, own))
			return refuse(kUnspecified);
		if (!n)
			return refuse(kNoCandidate);
		if ((looked && now - lookedMs < kLookMs) || (moved && now - movedMs < kMoveMs))
			return refuse(kUnspecified);
		looked = waiting = true;
		lookedMs = now;
		return kLook;
	}

	/* may we go to this one? 0: no; else the higher the better liked */
	int wanted(const uint8_t bssid[6]) const
	{
		for (int i = 0; i < n; i++)
			if (!memcmp(list[i].bssid, bssid, 6))
				return list[i].preference;
		return 0;
	}

	/* the look has ended */
	void found(const uint8_t bssid[6], uint64_t now)
	{
		answer(kAccept);
		memcpy(reply + 5, bssid, 6);
		replyLen = 11;
		moved = true;
		movedMs = now;
	}
	void nothing() { answer(kNoCandidate); }
	/* the link is over: nobody waits for an answer */
	void gone() { waiting = false; n = 0; }

private:
	void answer(uint8_t status)
	{
		waiting = false;
		reply[0] = kWnm;
		reply[1] = kResponse;
		reply[2] = token;
		reply[3] = status;
		reply[4] = 0;           /* minutes until it may throw us out: we don't ask for time */
		replyLen = 5;
	}
	Verdict refuse(uint8_t status) { answer(status); return kRefuse; }

	bool read(const uint8_t *p, size_t len, const uint8_t own[6])
	{
		if (len < 4)
			return false;
		const uint8_t mode = p[0];
		p += 4; len -= 4;       /* mode, timer (2), validity: we answer at once and don't need them */
		abridged = mode & kAbridged;
		imminent = mode & kImminent;
		if (mode & kTermination) {
			if (len < 12)
				return false;
			p += 12; len -= 12;
		}
		if (mode & kUrl) {
			if (len < 1 || len - 1 < p[0])
				return false;
			const size_t u = 1 + (size_t)p[0];
			p += u; len -= u;
		}
		if (!(mode & kList))
			return false;
		while (len >= 2) {
			const uint8_t id = p[0];
			const size_t l = p[1];
			if (len - 2 < l)
				return false;
			if (id == 52 && l >= 13 && n < kMost)
				add(p + 2, l, own);
			p += 2 + l; len -= 2 + l;
		}
		return true;
	}
	void add(const uint8_t *e, size_t l, const uint8_t own[6])
	{
		Candidate c;
		memcpy(c.bssid, e, 6);
		c.channel = e[11];
		c.preference = 1;       /* in the list without a word about it */
		for (size_t o = 13; o + 2 <= l && o + 2 + e[o + 1] <= l; o += 2 + (size_t)e[o + 1])
			if (e[o] == 3 && e[o + 1] == 1)
				c.preference = e[o + 2];
		/* classes 131 to 137 are 6 GHz: the same channel numbers, another band than we look in */
		if ((e[10] >= 131 && e[10] <= 137) || !c.preference || (c.bssid[0] & 1) || !c.channel || !memcmp(c.bssid, own, 6))
			return;
		list[n++] = c;
	}
};
#endif
