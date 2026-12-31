/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * The rules of AnathemaIntelSpeed: which speed an Intel processor is asked for. Ported from FreeBSD:
 *   sys/x86/cpufreq/hwpstate_intel.c  Copyright (c) 2018 Intel Corporation
 *   sys/x86/cpufreq/est.c             Copyright (c) 2004 Colin Percival, Copyright (c) 2005 Nate Lawson
 *   usr.sbin/powerd/powerd.c          Copyright (c) 2004 Colin Percival, Copyright (c) 2005 Nate Lawson
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHORS ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 * Only a speed is ever asked for, and only one the processor names itself. Voltage, power and temperature limits are other
 * registers (0x150, 0x1a2, 0x1fc, 0x610 and more); nothing here names them, and SpeedMsr::write refuses them.
 */
#pragma once
#include <stdint.h>

enum {
    kMsrPlatformInfo = 0xce,   // 15:8 highest ratio without turbo, 47:40 the most efficient one
    kMsrMperf = 0xe7,          // counts with the TSC while the processor is awake
    kMsrPerfCtl = 0x199,       // 15:8 the ratio asked for, bit 32: no turbo for this processor
    kMsrMiscEnable = 0x1a0,    // bit 16: speed steps are on, bit 38: turbo is off
    kMsrTurboLimit = 0x1ad,    // 7:0 highest ratio with one core awake
    kMsrHwpEnable = 0x770,     // bit 0, the whole package, stays set until the next reset
    kMsrHwpCap = 0x771,        // highest 7:0, guaranteed 15:8, efficient 23:16, lowest 31:24; faults while HWP is off
    kMsrHwpRequest = 0x774,    // minimum 7:0, maximum 15:8, desired 23:16, preference 31:24, window 41:32, package's 42
};
static const uint64_t kNoTurbo = 1ull << 38, kStepsOn = 1ull << 16, kRequestOff = 1ull << 32;

// the only registers that may be written
static inline bool speedMayWrite(uint32_t msr) {
    return msr == kMsrPerfCtl || msr == kMsrHwpEnable || msr == kMsrHwpRequest;
}

// steps: PERF_CTL as below, and MPERF to see the load. tried: a kind that ran on a real processor (Broadwell) or is older
struct SpeedCpu { bool hwp, steps, tried; };
// r1, r6: CPUID leaves 1 and 6 (eax, ebx, ecx, edx), 6 all zero if there is none
static inline SpeedCpu speedCpu(const uint32_t r1[4], const uint32_t r6[4]) {
    // Sandy Bridge to Comet Lake and Ice Lake: the ones whose 0xce, 0x199 and 0x1ad hold ratios as above. Older ones
    // keep a voltage in 0x199; the small cores (Atom) have other tables
    static const uint8_t older[] = { 0x2a, 0x2d, 0x3a, 0x3e, 0x3c, 0x3f, 0x45, 0x46, 0x3d, 0x47, 0x4f, 0x56 };    // to Broadwell
    static const uint8_t newer[] = { 0x4e, 0x5e, 0x55, 0x8e, 0x9e, 0xa5, 0xa6, 0x7d, 0x7e };                      // from Skylake on
    SpeedCpu c = { false, false, false };
    if (r1[2] >> 31) return c;    // a virtual machine: the host sets the speed
    c.hwp = r6[0] >> 7 & 1;
    if ((r1[0] >> 8 & 0xf) != 6 || !(r1[2] >> 7 & 1) || !(r6[2] & 1)) return c;
    const uint8_t model = (uint8_t)((r1[0] >> 4 & 0xf) | (r1[0] >> 12 & 0xf0));
    for (uint8_t k : older) c.steps |= k == model;
    c.tried = c.steps && !c.hwp;
    for (uint8_t k : newer) c.steps |= k == model;
    return c;
}

// ---------------------------------------------------------------- hardware-managed speed (HWP)

enum HwpState { kHwpOff, kHwpOn, kHwpRefused };
template <class Msr> HwpState hwpLook(Msr &m) {
    uint64_t on;
    if (!m.read(kMsrHwpEnable, &on)) return kHwpRefused;
    return on & 1 ? kHwpOn : kHwpOff;
}
// From the processor's own lowest to its own highest level, no desired level, no window, its own request and not the
// package's; the energy preference stays as it is. 0: the capability makes no sense
static inline uint64_t hwpRequest(uint64_t cap, uint64_t now, bool noTurbo) {
    const uint64_t highest = cap & 0xff, guaranteed = cap >> 8 & 0xff, lowest = cap >> 24 & 0xff;
    const uint64_t top = noTurbo && guaranteed ? guaranteed : highest;
    if (!lowest || highest < lowest || guaranteed > highest || top < lowest) return 0;
    return (now & ~0x7ff00ffffffull) | top << 8 | lowest;
}
enum HwpResult { kHwpSet, kHwpRight, kHwpOdd, kHwpFailed };    // right: it may go that high already
// `old`: what to put back when the driver leaves
template <class Msr> HwpResult hwpSet(Msr &m, uint64_t *old) {
    uint64_t cap, now, misc, on;
    if (!m.read(kMsrHwpEnable, &on)) return kHwpFailed;
    if (!(on & 1) && !m.write(kMsrHwpEnable, on | 1)) return kHwpFailed;    // the others can't be read before
    if (!m.read(kMsrHwpCap, &cap) || !m.read(kMsrHwpRequest, &now) || !m.read(kMsrMiscEnable, &misc)) return kHwpFailed;
    const uint64_t want = hwpRequest(cap, now, misc & kNoTurbo);
    if (!want) return kHwpOdd;
    *old = now;
    // the firmware's own range is kept if its top isn't below ours: after a reset it is 0xff
    if ((now >> 8 & 0xff) >= (want >> 8 & 0xff) && !(now >> 16 & 0xff) && !(now >> 42 & 1)) return kHwpRight;
    return m.write(kMsrHwpRequest, want) ? kHwpSet : kHwpFailed;
}

// ---------------------------------------------------------------- speed steps (PERF_CTL)

enum StepResult { kStepGood, kStepRight, kStepOff, kStepOdd, kStepRefused };    // right: it asks for the most already
// idle: what the firmware asked for, so an idle PC asks for no more than without this driver
struct Steps { uint8_t idle, busy; uint64_t old; };
template <class Msr> StepResult stepLook(Msr &m, Steps *s) {
    uint64_t misc, info, turbo, mperf;
    if (!m.read(kMsrMiscEnable, &misc) || !m.read(kMsrPlatformInfo, &info) || !m.read(kMsrTurboLimit, &turbo) ||
        !m.read(kMsrPerfCtl, &s->old) || !m.read(kMsrMperf, &mperf)) return kStepRefused;
    const uint8_t base = info >> 8 & 0xff, efficient = info >> 40 & 0xff, one = turbo & 0xff, now = s->old >> 8 & 0xff;
    if (!(misc & kStepsOn)) return kStepOff;
    if (!efficient || efficient > base || base > one || one > 80) return kStepOdd;
    s->busy = misc & kNoTurbo ? base : one;
    s->idle = now < efficient ? base : now;
    return s->idle >= s->busy ? kStepRight : kStepGood;
}
// est.c's write: only the ratio changes, bit 32 and the rest stay
static inline uint64_t stepValue(uint64_t old, uint8_t ratio) { return (old & ~0xffffull) | (uint64_t)ratio << 8; }

// powerd's "adaptive" rule, the one it uses on battery: `load` is the sum of all processors' busy time in percent
enum { kPollMs = 250, kQuietMs = 500, kQuietPolls = 120, kRunningMark = 75, kIdleMark = 50 };
struct Governor {
    uint32_t freq, floor, top, quiet;    // in hundredths of a ratio; polls at the floor
    void begin(uint8_t low, uint8_t high) { freq = floor = low * 100u; top = high * 100u; quiet = 0; }
    uint8_t ratio() const { return (uint8_t)((freq + 99) / 100); }
    uint8_t next(uint32_t load) {
        if (load > kRunningMark) {
            freq = load > 95 ? freq * 2 : freq * load / kRunningMark;
            if (freq > top) freq = top;
        } else if (load < kIdleMark && ratio() * 100u * load < (freq * 7 / 8 + 99) / 100 * 100 * kRunningMark) {
            freq = freq * 7 / 8;
            if (freq < floor) freq = floor;
        }
        quiet = freq == floor ? quiet + 1 : 0;
        return ratio();
    }
    uint32_t wait() const { return quiet > kQuietPolls ? kQuietMs : kPollMs; }
};

// How much of the time since the last look this processor was awake, in percent
struct Load {
    uint64_t mperf, tsc;
    uint32_t next(uint64_t m, uint64_t t) {
        const uint64_t dm = m - mperf, dt = t - tsc;
        const bool first = !tsc || t <= tsc || m < mperf;
        mperf = m; tsc = t;
        if (first) return 0;
        return dm >= dt ? 100 : (uint32_t)(dm / (dt / 100 + 1));
    }
};
