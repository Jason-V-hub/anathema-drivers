// AnathemaIntelSpeed.cpp itself on a made-up IOKit with made-up processors: see test_driver.sh. The registers are strict: a
// write to any register but the three, a ratio or level the processor didn't name, or a changed other bit counts as wrong.
#include "../shared/test_iokit.h"
#include <strings.h>
typedef int32_t SInt32;
#define OSIncrementAtomic(p) (++*(p))
#define OSAddAtomic(n, p) (*(p) += (n))
#define mp_rendezvous_no_intrs mp_rendezvous_no_intrs_
#define rdmsr_carefully rdmsr_carefully_
#define wrmsr_carefully wrmsr_carefully_
#define cpu_number cpu_number_
#define PE_parse_boot_argn bootArg
static int64_t speedArg = -1; static const char *offArg;    // -1: anspeed isn't among the boot arguments
static bool bootArg(const char *n, void *p, int size) {
    if (!strcmp(n, "anspeed")) { if (speedArg < 0) return false; const uint32_t v = (uint32_t)speedArg; memcpy(p, &v, 4); return true; }
    if (!strcmp(n, "anx_off") && offArg) { snprintf((char *)p, size, "%s", offArg); return true; }
    return false;
}
static void fakeCpuid(uint32_t leaf, uint32_t r[4]);
static uint64_t fakeTsc();
#include "driver.inc"

static int bad, checks;
static void ok(bool yes, const char *what) { checks++; if (!yes) printf("FAILED: %s (last line: %s)\n", what, lastLog); bad += !yes; }

enum { kMsrs = 8 };
static const uint32_t names[kMsrs] = { 0xce, 0xe7, 0x199, 0x1a0, 0x1ad, 0x770, 0x771, 0x774 };
struct Chip { uint64_t v[kMsrs], first[kMsrs]; bool noRead[kMsrs], noWrite[kMsrs]; unsigned load; };
static Chip chip[80]; static int cpu, cpus, wrong, writes, rounds, number = -1;
static bool hwpPart; static uint32_t signature, leaves, ecx1, eax6, ecx6, vendor; static uint64_t tsc;
static int at(uint32_t msr) { for (int i = 0; i < kMsrs; i++) if (names[i] == msr) return i; return -1; }
static uint64_t &reg(int c, uint32_t msr) { return chip[c].v[at(msr)]; }
static void fakeCpuid(uint32_t leaf, uint32_t r[4]) {
    r[0] = r[1] = r[2] = r[3] = 0;
    if (!leaf) { r[0] = leaves; r[1] = vendor; r[3] = 0x49656e69; r[2] = 0x6c65746e; }
    if (leaf == 1) { r[0] = signature; r[2] = ecx1; }
    if (leaf == 6) { r[0] = eax6; r[2] = ecx6; }
}
static uint64_t fakeTsc() { return tsc; }
static bool there(uint32_t msr) { return msr < 0x770 || (hwpPart && (msr == 0x770 || (reg(0, 0x770) & 1))); }
extern "C" int cpu_number_() { return number >= 0 ? number : cpu; }
extern "C" void mp_rendezvous_no_intrs_(void (*f)(void *), void *arg) { rounds++; for (cpu = 0; cpu < cpus; cpu++) f(arg); cpu = 0; }
extern "C" int rdmsr_carefully_(uint32_t msr, uint32_t *lo, uint32_t *hi) {
    const int i = at(msr);
    if (i < 0) { wrong++; return 1; }
    if (chip[cpu].noRead[i] || !there(msr)) return 1;
    const uint64_t v = chip[cpu].v[i]; *lo = (uint32_t)v; *hi = (uint32_t)(v >> 32);
    return 0;
}
extern "C" int wrmsr_carefully_(uint32_t msr, uint64_t v) {
    const int i = at(msr);
    if (i < 0) { wrong++; return 1; }
    if (chip[cpu].noWrite[i] || !there(msr)) return 1;
    writes++;
    const uint64_t old = chip[cpu].v[i], first = chip[cpu].first[i];
    if (msr == 0x199) {
        const uint8_t r = v >> 8 & 0xff, most = reg(cpu, 0x1a0) >> 38 & 1 ? reg(cpu, 0xce) >> 8 : reg(cpu, 0x1ad);
        if ((v ^ old) >> 16 || (v != first && ((v & 0xff) || r < (reg(cpu, 0xce) >> 40 & 0xff) || r > most))) wrong++;
    } else if (msr == 0x774) {
        const uint64_t cap = reg(cpu, 0x771);
        if (v != first && ((v ^ old) >> 24 & ~(1ull << 18) & ~0x3ff00ull || (v >> 8 & 0xff) > (cap & 0xff) || (v & 0xff) != cap >> 24)) wrong++;
    } else if (msr == 0x770) {
        if (v != (old | 1)) wrong++;
        for (int c = 0; c < cpus; c++) reg(c, 0x770) = v;    // the whole package
    } else wrong++;
    chip[cpu].v[i] = v;
    return 0;
}

// a Core i7-5650U as the MacBook Air 7,2 has it: 500 MHz to 2.2 GHz, turbo 3.2
static void reset(int c) { for (int i = 0; i < kMsrs; i++) chip[c].v[i] = chip[c].first[i]; }
static void put(int c, uint32_t msr, uint64_t v) { reg(c, msr) = chip[c].first[at(msr)] = v; }
static void broadwell() {
    memset((void *)chip, 0, sizeof(chip));
    cpus = 4; wrong = writes = rounds = 0; number = -1; hwpPart = false; tsc = 1000000; failAt = asked = 0; speedArg = -1; saidNo = false; offArg = nullptr;
    vendor = 0x756e6547; signature = 0x306d4; leaves = 0x14; ecx1 = 1u << 7; eax6 = 0x77; ecx6 = 9;
    for (int c = 0; c < cpus; c++) {
        put(c, 0xce, 5ull << 40 | 22 << 8); put(c, 0x1ad, 0x1d1d1d1d1d1d1f20); put(c, 0x199, 21 << 8); put(c, 0x1a0, 0x850089);
    }
}
static void skylake() {    // HWP there, the firmware left it off; asked for with anspeed=1
    broadwell(); speedArg = 1; hwpPart = true; signature = 0x906ec; eax6 = 0x1f7;
    for (int c = 0; c < cpus; c++) { put(c, 0x771, 0x01081e32); put(c, 0x774, 0x8000ff01); }
}
static void raptor() { skylake(); signature = 0xb06a2; cpus = 8; for (int c = 0; c < 8; c++) { chip[c] = chip[0]; put(c, 0x771, c < 4 ? 0x01131f44 : 0x010f1a2a); put(c, 0x774, 0x80002001); } }

static AnathemaIntelSpeed *make(IOService *on) {
    auto *d = new AnathemaIntelSpeed; d->attach(on);
    if (d->start(on)) return d;
    d->detach(on); d->release(); return nullptr;
}
static void drop(AnathemaIntelSpeed *d, IOService *on) { d->stop(on); ok(!d->pm, "unloaded: out of the power tree"); d->detach(on); d->release(); }
static int s_odd(AnathemaIntelSpeed *d) { return d->s.result[kHwpOdd]; }
static IOTimerEventSource *clockOf(AnathemaIntelSpeed *d) { return d->timer; }
// so many polls with so many processors busy
static void run(AnathemaIntelSpeed *d, int polls, int busy, int percent = 100) {
    for (; polls-- && clockOf(d)->armed;) {
        tsc += 550000000;
        for (int c = 0; c < cpus; c++) reg(c, 0xe7) += 5500000ull * (c < busy ? percent : 1);
        clockOf(d)->armed = false;
        clockOf(d)->action(d, clockOf(d));
    }
}
static unsigned ratio(int c) { return reg(c, 0x199) >> 8 & 0xff; }
static bool all(unsigned r) { for (int c = 0; c < cpus; c++) if (ratio(c) != r) return false; return true; }
static bool untouched() { return !writes && !wrong; }

int main() {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    auto *on = new IOService; const int before = objects;
    AnathemaIntelSpeed *d;

    broadwell(); d = make(on);
    ok(d && d->pm && !writes, "Broadwell: starts and writes nothing before there is load");
    run(d, 1, 4); ok(all(21), "the first look only counts");
    run(d, 1, 1); ok(all(32), "one busy thread: the highest step at the next poll");
    run(d, 40, 4); ok(all(32) && clockOf(d)->ms == 250, "held under load");
    run(d, 20, 1, 60); ok(all(32), "held under a middling one");
    run(d, 2, 0); ok(!all(21), "not dropped at once");
    run(d, 20, 0); ok(all(21), "idle: exactly the firmware's step");
    { const int w = writes; run(d, 200, 0); ok(writes == w && clockOf(d)->ms == 500, "a quiet PC: nothing written, looked at half as often"); }
    run(d, 2, 1); ok(all(32) && clockOf(d)->ms == 250, "and up again");
    run(d, 20, 1, 20); ok(all(21), "a light load doesn't hold it");
    run(d, 1, 1, 85); ok(all(24), "a fairly busy one: step by step");
    run(d, 2, 1);
    d->setPowerState(0, d); ok(all(21) && !clockOf(d)->armed, "asleep: the firmware's step, no timer");
    clockOf(d)->action(d, clockOf(d)); ok(!clockOf(d)->armed && all(21), "a late timer does nothing during sleep");
    for (int c = 0; c < 4; c++) { put(c, 0x199, 18 << 8); reg(c, 0xe7) = 5; } tsc = 10;    // the firmware chose another one
    d->setPowerState(1, d); run(d, 1, 4); ok(all(18), "awake: looks again");
    run(d, 1, 4); ok(all(32), "and speeds up again");
    d->setPowerState(1, d); ok(all(32), "a second wake call changes nothing");
    drop(d, on); ok(all(18) && !wrong, "unloaded: the firmware's step");
    for (int i = 0; i < 5; i++) { broadwell(); d = make(on); ok(d, "loaded again"); if (d) { run(d, 3, 4); ok(all(32), "works again"); drop(d, on); } }

    skylake(); speedArg = -1; d = make(on); ok(!d && strstr(lastLog, "anspeed=1"), "HWP, not asked for: the log names the switch"); if (d) drop(d, on);
    broadwell(); speedArg = 1; d = make(on); ok(d && !writes, "Broadwell with anspeed=1: starts as without it"); run(d, 3, 4); ok(all(32) && !wrong, "and gets its turbo"); drop(d, on);
    broadwell(); signature = 0x506e3; d = make(on); ok(!d && untouched() && strstr(lastLog, "anspeed=1"), "Skylake whose firmware hides HWP: not by itself"); if (d) drop(d, on);
    broadwell(); signature = 0x506e3; speedArg = 1; d = make(on); ok(d, "asked for: speed steps"); if (d) { run(d, 3, 4); ok(all(32) && !wrong, "and gets its turbo"); drop(d, on); }
    for (uint32_t m : { 0x206a7u, 0x206d7u, 0x306a9u, 0x306e4u, 0x306c3u, 0x306f2u, 0x40651u, 0x40661u, 0x306d4u, 0x40671u, 0x406f1u, 0x50663u }) {
        broadwell(); signature = m; d = make(on); ok(d, "Sandy Bridge to Broadwell: by itself"); if (d) { run(d, 3, 4); ok(all(32) && !wrong, "with its turbo"); drop(d, on); }
    }
    for (uint32_t m : { 0x406e3u, 0x506e3u, 0x50654u, 0x806eau, 0x906ecu, 0xa0653u, 0xa0660u, 0x706d5u, 0x706e5u }) {
        broadwell(); signature = m; d = make(on); ok(!d && untouched(), "Skylake and newer without HWP: not by itself"); if (d) drop(d, on);
        broadwell(); signature = m; eax6 = 0x1f7; hwpPart = true; d = make(on); ok(!d && untouched(), "Skylake and newer with HWP: not by itself"); if (d) drop(d, on);
    }
    broadwell(); signature = 0x406f1; eax6 = 0x1f7; hwpPart = true; d = make(on); ok(!d && untouched(), "a Broadwell with HWP: not by itself"); if (d) drop(d, on);

    broadwell(); for (int c = 0; c < 4; c++) put(c, 0x199, 21 << 8 | 1ull << 32); d = make(on); run(d, 3, 4);
    ok(all(32) && reg(0, 0x199) >> 32 == 1, "the other bits stay"); drop(d, on);
    broadwell(); for (int c = 0; c < 4; c++) put(c, 0x1a0, 0x850089 | 1ull << 38); d = make(on); run(d, 3, 4);
    ok(all(22) && !wrong, "turbo switched off by the owner: no more than the base clock"); drop(d, on);
    broadwell(); put(2, 0x199, 0); d = make(on); run(d, 3, 4); run(d, 30, 0);
    ok(ratio(2) == 22 && ratio(1) == 21 && !wrong, "a processor whose register is empty idles at the base clock"); drop(d, on);

    struct { const char *what; void (*plant)(); } no[] = {
        { "a virtual machine", [] { ecx1 |= 1u << 31; } },
        { "a virtual machine with HWP", [] { skylake(); ecx1 |= 1u << 31; } },
        { "another maker", [] { vendor = 0x68747541; } },
        { "an unknown model", [] { signature = 0x306e8 & ~0xf00f0 | 0x100c0; } },
        { "a virtual machine, anspeed=1", [] { ecx1 |= 1u << 31; speedArg = 1; } },
        { "an unknown model, anspeed=1", [] { signature = 0x306e8 & ~0xf00f0 | 0x100c0; speedArg = 1; } },
        { "Nehalem", [] { signature = 0x106e5; } },
        { "another family", [] { signature = 0x30fd4; } },
        { "no leaf 6", [] { leaves = 5; } },
        { "no MPERF", [] { ecx6 = 8; } },
        { "no speed steps in CPUID", [] { ecx1 = 0; } },
        { "speed steps switched off", [] { put(1, 0x1a0, 0); } },
        { "anspeed=0", [] { speedArg = 0; } },
        { "HWP, not asked for", [] { skylake(); speedArg = -1; } },
        { "HWP switched on by the firmware, not asked for", [] { skylake(); speedArg = -1; for (int c = 0; c < 4; c++) put(c, 0x770, 1); } },
        { "hybrid, not asked for", [] { raptor(); speedArg = -1; } },
        { "HWP on a model with no speed steps, not asked for", [] { skylake(); speedArg = -1; ecx1 = 0; } },
        { "HWP, anspeed=0", [] { skylake(); speedArg = 0; } },
        { "HWP, anspeed=2", [] { skylake(); speedArg = 2; } },
        { "HWP, anspeed=1 and anx_off=intelspeed", [] { skylake(); offArg = "intelspeed"; } },
        { "anx_off=intelspeed", [] { offArg = "hda,intelspeed"; } },
        { "all zero", [] { for (int c = 0; c < 4; c++) put(c, 0xce, 0); } },
        { "all ones", [] { for (int c = 0; c < 4; c++) for (uint32_t m : names) put(c, m, ~0ull); } },
        { "one processor all ones", [] { for (uint32_t m : names) put(3, m, ~0ull); } },
        { "turbo below base", [] { for (int c = 0; c < 4; c++) { put(c, 0x1ad, 10); put(c, 0x199, 8 << 8); } } },
        { "turbo of 200", [] { for (int c = 0; c < 4; c++) put(c, 0x1ad, 200); } },
        { "efficient above base", [] { put(2, 0xce, 30ull << 40 | 22 << 8); } },
        { "processors that differ", [] { put(3, 0x1ad, 30); } },
        { "already at the top", [] { for (int c = 0; c < 4; c++) put(c, 0x199, 32 << 8); } },
        { "a processor number out of range", [] { number = 64; } },
        { "a negative processor number", [] { number = -1; cpus = 70; for (int c = 4; c < 70; c++) chip[c] = chip[0]; } },
        { "HWP: one processor refuses to say", [] { skylake(); chip[3].noRead[at(0x770)] = true; } },
    };
    for (auto &n : no) { broadwell(); n.plant(); d = make(on); ok(!d && untouched(), n.what); if (d) drop(d, on);
        const int r = rounds; const unsigned l = logLines; d = make(on); ok(!d && rounds == r && logLines == l, "tried again by macOS: no second line"); if (d) drop(d, on); }
    for (uint32_t m : { 0xceu, 0xe7u, 0x199u, 0x1a0u, 0x1adu }) for (int c = 0; c < 4; c++) {
        broadwell(); chip[c].noRead[at(m)] = true; d = make(on); ok(!d && untouched(), "a register that faults at the look"); if (d) drop(d, on);
    }
    for (int c = 0; c < 4; c++) {
        broadwell(); d = make(on); run(d, 1, 4); chip[c].noWrite[at(0x199)] = true; run(d, 5, 4);
        bool back = true; for (int k = 0; k < 4; k++) back &= ratio(k) == 21;
        ok(back && !clockOf(d)->armed && strstr(lastLog, "refused"), "a refused write: all back, timer over"); d->setPowerState(0, d); d->setPowerState(1, d);
        ok(!clockOf(d)->armed, "and it stays over after a sleep"); drop(d, on);
        broadwell(); d = make(on); run(d, 3, 4); chip[c].noRead[at(0xe7)] = true; run(d, 2, 4);
        ok(all(21) && !clockOf(d)->armed, "a counter that stops answering: the same"); drop(d, on);
    }

    skylake(); d = make(on);
    ok(d && !wrong && !clockOf(d)->armed, "HWP: set once, no timer");
    ok(reg(3, 0x770) & 1, "switched on");
    for (int c = 0; c < 4; c++) ok(reg(c, 0x774) == 0x8000ff01 || reg(c, 0x774) == 0x80003201, "HWP: full range, preference kept");
    drop(d, on); ok(reg(0, 0x774) == 0x8000ff01, "HWP: unloaded");
    raptor(); d = make(on);
    ok(d && (reg(0, 0x774) >> 8 & 0xff) == 0x44 && (reg(7, 0x774) >> 8 & 0xff) == 0x2a, "hybrid: each processor its own highest level");
    ok(reg(0, 0x774) >> 24 == 0x80 && !wrong, "hybrid: the energy preference stays");
    d->setPowerState(0, d); for (int c = 0; c < 8; c++) reset(c);
    d->setPowerState(1, d); ok((reg(0, 0x774) >> 8 & 0xff) == 0x44 && reg(0, 0x770) & 1, "HWP: set again after sleep");
    drop(d, on); ok(reg(0, 0x774) == 0x80002001 && reg(7, 0x774) == 0x80002001 && !wrong, "HWP: unloaded, the firmware's range");
    raptor(); for (int c = 0; c < 8; c++) put(c, 0x1a0, 1ull << 38 | 1 << 16); for (int c = 0; c < 8; c++) put(c, 0x774, 0x80001001); d = make(on);
    ok((reg(0, 0x774) >> 8 & 0xff) == 0x1f && (reg(7, 0x774) >> 8 & 0xff) == 0x1a, "HWP: turbo off: the guaranteed level"); drop(d, on);
    for (uint64_t odd : { 0x50131f44ull, 0x00131f44ull, 0x01136044ull }) { raptor(); put(2, 0x771, odd); d = make(on); ok(d && reg(2, 0x774) == 0x80002001 && s_odd(d) == 1, "HWP: levels that make no sense"); drop(d, on); }
    raptor(); put(2, 0x771, 0); d = make(on); ok(d && reg(2, 0x774) == 0x80002001 && (reg(3, 0x774) >> 8 & 0xff) == 0x44, "HWP: odd levels: that processor alone stays"); drop(d, on);
    for (uint32_t m : { 0x770u, 0x774u }) { raptor(); chip[1].noWrite[at(m)] = true; d = make(on); ok(!wrong, "HWP: a refused write"); if (d) drop(d, on); }
    raptor(); for (int c = 0; c < 8; c++) { put(c, 0x774, 0x30ull << 16 | 0x80004401 | 1ull << 42 | 5ull << 32); } d = make(on);
    ok(reg(0, 0x774) == 0x80004401, "HWP: a fixed level, a window and the package's request go"); drop(d, on);

    for (int place = 1; place < 12; place++) for (bool stay : { false, true }) {
        broadwell(); auto *e = new AnathemaIntelSpeed; const int l = locks; failAt = place; failOn = stay; asked = 0;
        const bool up = e->attach(on) && e->start(on); failAt = 0;
        ok(up || (!writes && !e->pm && locks == l), "memory refused");
        if (up) e->stop(on);
        e->detach(on); e->release();
    }
    ok(objects == before && !locks, "nothing left behind");
    on->release();
    printf("intel speed driver: %d checks, %s\n", checks, bad ? "FAILED" : "ok");
    return bad != 0;
}
