// AnathemaIntelSpeed: lets Intel processors reach their turbo speed. Apple's own speed control (XCPM) is off in our kernel
// (it stops PCs that aren't Macs), so a processor stayed at the step its firmware left behind. Processors that manage their speed
// themselves (HWP) get their own full range; older ones get powerd's rule: the highest step under load, the firmware's
// step otherwise. How warm it gets and how much it draws is still the processor's own business: no limit is touched.
// By itself only up to Broadwell: no newer processor, and none with HWP, has run this yet, so those wait for boot-arg anspeed=1.
// Not in a virtual machine. anspeed=0 or anx_off=intelspeed leaves every processor as the firmware set it up.
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOWorkLoop.h>
#include <pexpert/pexpert.h>
#include "speed.h"
#include "../shared/anx_off.h"

extern "C" {    // com.apple.kpi.unsupported, in no public header
void mp_rendezvous_no_intrs(void (*action)(void *), void *arg);
int cpu_number(void);
int rdmsr_carefully(uint32_t msr, uint32_t *lo, uint32_t *hi);    // 0, or 1 when the MSR faults
int wrmsr_carefully(uint32_t msr, uint64_t value);                // the same
}

static void cpuid(uint32_t leaf, uint32_t r[4]) {
    __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(leaf), "c"(0));
}
static uint64_t rdtsc() {
    uint32_t lo, hi;
    __asm__ volatile("lfence; rdtsc" : "=a"(lo), "=d"(hi));
    return (uint64_t)hi << 32 | lo;
}
struct SpeedMsr {
    bool read(uint32_t msr, uint64_t *v) {
        uint32_t lo = 0, hi = 0;
        if (rdmsr_carefully(msr, &lo, &hi)) return false;
        *v = (uint64_t)hi << 32 | lo;
        return true;
    }
    bool write(uint32_t msr, uint64_t v) { return speedMayWrite(msr) && !wrmsr_carefully(msr, v); }
};

enum { kMaxCpus = 64, kResults = 5 };    // 64: the kernel's own limit
struct Cpu { Steps steps; Load load; uint64_t old; uint8_t ratio; bool set; };
struct Speed {
    SpeedCpu kind;
    Governor governor;
    Cpu cpu[kMaxCpus];
    // of one round over all processors
    SInt32 cpus, many, result[kResults], load, failed;
    uint8_t ratio;
};
static Cpu *mine(Speed *s) {
    const int n = cpu_number();
    OSIncrementAtomic(&s->cpus);
    if (n >= 0 && n < kMaxCpus) return &s->cpu[n];
    OSIncrementAtomic(&s->many);
    return nullptr;
}
static void hwpCheck(void *arg) {
    Speed *s = (Speed *)arg; SpeedMsr m;
    if (mine(s)) OSIncrementAtomic(&s->result[hwpLook(m)]);
}
static void hwpApply(void *arg) {
    Speed *s = (Speed *)arg; SpeedMsr m; uint64_t old;
    Cpu *c = mine(s);
    if (!c) return;
    const HwpResult r = hwpSet(m, &old);
    if (r == kHwpSet) { c->old = old; c->set = true; }
    OSIncrementAtomic(&s->result[r]);
}
static void hwpRestore(void *arg) {
    Speed *s = (Speed *)arg; SpeedMsr m;
    Cpu *c = mine(s);
    if (c && c->set) m.write(kMsrHwpRequest, c->old);
}
static void stepCheck(void *arg) {
    Speed *s = (Speed *)arg; SpeedMsr m;
    Cpu *c = mine(s);
    if (!c) return;
    c->ratio = 0;
    OSIncrementAtomic(&s->result[stepLook(m, &c->steps)]);
}
static void stepLoad(void *arg) {
    Speed *s = (Speed *)arg; SpeedMsr m; uint64_t mperf;
    Cpu *c = mine(s);
    if (!c) return;
    if (!m.read(kMsrMperf, &mperf)) { OSIncrementAtomic(&s->failed); return; }
    OSAddAtomic((SInt32)c->load.next(mperf, rdtsc()), &s->load);
}
static void stepSet(void *arg) {
    Speed *s = (Speed *)arg; SpeedMsr m;
    Cpu *c = mine(s);
    if (!c) return;
    const uint8_t want = s->ratio > c->steps.idle ? s->ratio : c->steps.idle;
    if (want == c->ratio) return;
    if (!m.write(kMsrPerfCtl, stepValue(c->steps.old, want))) { OSIncrementAtomic(&s->failed); return; }
    c->ratio = want;
}
static void stepRestore(void *arg) {
    Speed *s = (Speed *)arg; SpeedMsr m;
    Cpu *c = mine(s);
    if (c && c->ratio) { m.write(kMsrPerfCtl, c->steps.old); c->ratio = 0; }
}

class AnathemaIntelSpeed : public IOService {
    OSDeclareDefaultStructors(AnathemaIntelSpeed)
    Speed s;
    IOLock *lock;
    IOWorkLoop *loop;
    IOTimerEventSource *timer;
    bool asleep, governed;
    void round(void (*action)(void *));
    bool setHwp(bool say);
    bool lookAtSteps(bool say);
    void tick();
    static void ticked(OSObject *me, IOTimerEventSource *) { ((AnathemaIntelSpeed *)me)->tick(); }
    void leave();
public:
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    IOReturn setPowerState(unsigned long state, IOService *) override;
};
OSDefineMetaClassAndStructors(AnathemaIntelSpeed, IOService)

void AnathemaIntelSpeed::round(void (*action)(void *)) {
    s.cpus = s.many = s.load = s.failed = 0;
    bzero(s.result, sizeof(s.result));
    mp_rendezvous_no_intrs(action, &s);
}

// Written only if every processor has the registers
bool AnathemaIntelSpeed::setHwp(bool say) {
    round(hwpCheck);
    if (s.many || s.result[kHwpRefused]) {
        IOLog("AnathemaIntelSpeed: %d of %d processors refuse the HWP registers, left alone\n", (int)(s.many + s.result[kHwpRefused]), (int)s.cpus);
        return false;
    }
    const int off = s.result[kHwpOff];
    round(hwpApply);
    if (say || s.result[kHwpOdd] || s.result[kHwpFailed])
        IOLog("AnathemaIntelSpeed: HWP (%s): %d processors set, %d were right, %d odd, %d refused\n", off ? "was off" : "was on",
              (int)s.result[kHwpSet], (int)s.result[kHwpRight], (int)s.result[kHwpOdd], (int)s.result[kHwpFailed]);
    return true;
}

bool AnathemaIntelSpeed::lookAtSteps(bool say) {
    round(stepCheck);
    const int good = s.result[kStepGood] + s.result[kStepRight];
    uint8_t low = 0xff, high = 0;
    bool same = true;
    for (const Cpu &c : s.cpu) if (c.steps.busy) {
        if (high && high != c.steps.busy) same = false;
        high = c.steps.busy;
        if (c.steps.idle < low) low = c.steps.idle;
    }
    if (s.many || good != s.cpus || !same) {
        IOLog("AnathemaIntelSpeed: %d of %d processors usable (steps off %d, odd values %d, refused %d), left alone\n", good, (int)s.cpus,
                       (int)s.result[kStepOff], (int)s.result[kStepOdd], (int)s.result[kStepRefused]);
        return false;
    }
    if (!s.result[kStepGood]) {
        IOLog("AnathemaIntelSpeed: the firmware asks for the highest speed (%u) already, left alone\n", high);
        return false;
    }
    s.governor.begin(low, high);
    if (say) IOLog("AnathemaIntelSpeed: %d processors, ratio %u when idle and up to %u under load (register was 0x%llx)\n", (int)s.cpus, low, high,
                   (unsigned long long)s.cpu[0].steps.old);
    return true;
}

// The timer's; under the lock, so it never runs into a sleep
void AnathemaIntelSpeed::tick() {
    IOLockLock(lock);
    if (governed && !asleep) {
        round(stepLoad);
        const uint8_t before = s.governor.ratio();
        s.ratio = s.governor.next((uint32_t)s.load);
        bool failed = s.failed;
        if (!failed && s.ratio != before) { round(stepSet); failed = s.failed; }
        if (failed) {
            IOLog("AnathemaIntelSpeed: a processor refused a register, back to the firmware's speed\n");
            round(stepRestore);
            governed = false;
        } else timer->setTimeoutMS(s.governor.wait());
    }
    IOLockUnlock(lock);
}

void AnathemaIntelSpeed::leave() {
    if (timer && loop) {
        timer->cancelTimeout();
        loop->removeEventSource(timer);
    }
    OSSafeReleaseNULL(timer);
    OSSafeReleaseNULL(loop);
    if (lock) IOLockFree(lock);
    lock = nullptr;
}

// macOS tries a start that failed again, five times and more: the answer stays no, with one line in the log
static bool saidNo;

// Info.plist waits for IOBSD: matched earlier, only the boot processor runs yet, and the others would be left out
bool AnathemaIntelSpeed::start(IOService *provider) {
    uint32_t r[4], r1[4], r6[4] = { 0, 0, 0, 0 }, arg = 0;
    if (saidNo) return false;
    const bool given = PE_parse_boot_argn("anspeed", &arg, sizeof(arg)), off = given && !arg, asked = given && arg == 1;
    cpuid(0, r);
    if (off || r[1] != 0x756e6547 || r[3] != 0x49656e69 || r[2] != 0x6c65746e || anxOff("intelspeed")) {    // GenuineIntel
        saidNo = true;
        return false;
    }
    cpuid(1, r1);
    if (r[0] >= 6) cpuid(6, r6);
    s.kind = speedCpu(r1, r6);
    if (!s.kind.hwp && !s.kind.steps) {
        IOLog("AnathemaIntelSpeed: %s, left alone\n", r1[2] >> 31 ? "a virtual machine" : "a processor it doesn't know");
        saidNo = true;
        return false;
    }
    if (!s.kind.tried && !asked) {
        IOLog("AnathemaIntelSpeed: %s, not tried on a real one yet, left alone (boot argument anspeed=1 turns it on)\n",
              s.kind.hwp ? "a processor with HWP" : "a processor newer than Broadwell");
        saidNo = true;
        return false;
    }
    if (!IOService::start(provider)) return false;
    lock = IOLockAlloc();
    loop = IOWorkLoop::workLoop();
    timer = IOTimerEventSource::timerEventSource(this, ticked);
    const bool ready = lock && loop && timer && loop->addEventSource(timer) == kIOReturnSuccess;
    if (!ready || !(s.kind.hwp ? setHwp(true) : (governed = lookAtSteps(true)))) {
        saidNo = ready;
        leave();
        IOService::stop(provider);
        return false;
    }
    static IOPMPowerState states[2] = {
        {kIOPMPowerStateVersion1, 0, 0, 0},
        {kIOPMPowerStateVersion1, kIOPMDeviceUsable, kIOPMPowerOn, kIOPMPowerOn},
    };
    PMinit();
    provider->joinPMtree(this);
    registerPowerDriver(this, states, 2);
    makeUsable();
    if (governed) timer->setTimeoutMS(kPollMs);
    return true;
}

// Unloaded by hand: the firmware's speed again (HWP itself stays on until the next restart, no processor can switch it off)
void AnathemaIntelSpeed::stop(IOService *provider) {
    PMstop();
    if (lock) {
        IOLockLock(lock);
        round(s.kind.hwp ? hwpRestore : stepRestore);
        governed = false;
        asleep = true;
        IOLockUnlock(lock);
    }
    leave();
    IOService::stop(provider);
}

// S3 resets the registers, and the firmware sets its own again: looked at and set anew
IOReturn AnathemaIntelSpeed::setPowerState(unsigned long state, IOService *) {
    IOLockLock(lock);
    if (!state && !asleep) {
        timer->cancelTimeout();
        if (governed) round(stepRestore);
    } else if (state && asleep) {
        if (s.kind.hwp) setHwp(false);
        else if (governed && (governed = lookAtSteps(false))) timer->setTimeoutMS(kPollMs);
    }
    asleep = !state;
    IOLockUnlock(lock);
    return IOPMAckImplied;
}
