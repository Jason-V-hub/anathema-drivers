/* A trackpad of ours as Apple's multitouch drivers know one: frames of fingers go in (TouchFrame), macOS makes the pointer and all
 * gestures itself. Shared by the kexts that read a touchpad; how the fingers come is theirs. A class name may exist once in the
 * kernel, so each kext names its own before the include:
 *   #define TRACKPAD_CLASS AnathemaTrackpad           the class
 *   #define TRACKPAD_LOG "AnathemaI2CHID: trackpad: "  before each log line: a literal, or the unified log drops the line
 * and has IOHIDDevice.h, IOBufferMemoryDescriptor.h, IOLib.h and clock.h included. */
#pragma once
#include "apple_trackpad.h"
#include "touch_track.h"
#define TRACKPAD_WITH(macro, ...) macro(__VA_ARGS__)       // so that the name is put in before it is made a string

static uint32_t nowTicks() {            // 100 us
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return (uint32_t)(ns / 100000);
}

class TRACKPAD_CLASS : public IOHIDDevice {
    TRACKPAD_WITH(OSDeclareDefaultStructors, TRACKPAD_CLASS)
public:
    AppleTrackpad mt;
    TouchTrack track = {};
    TouchAssembler assembler;
    const char *transport = "I2C";
    uint32_t location;
    uint8_t asked;                          // what feature report 1 was last asked about
    uint32_t refused;                       // reports already said no to, one log line each
    volatile bool on;                       // Apple's driver has switched multitouch on
    volatile bool switched;                 // and that is news to the thread that reads: what was down before is over
    void (*fingers)(IOHIDDevice *pad);      // asks the pad for fingers or for a mouse, as "on" says
    IOHIDDevice *device;                    // the pad, retained: Apple's driver may still ask when it is gone

    void free() override { OSSafeReleaseNULL(device); IOHIDDevice::free(); }

    IOReturn newReportDescriptor(IOMemoryDescriptor **descriptor) const override {
        *descriptor = IOBufferMemoryDescriptor::withBytes(AppleTrackpad::kDescriptor, sizeof(AppleTrackpad::kDescriptor), kIODirectionOut);
        return *descriptor ? kIOReturnSuccess : kIOReturnNoMemory;
    }
    OSString *newTransportString() const override { return OSString::withCString(transport); }
    OSString *newManufacturerString() const override { return OSString::withCString("Apple Inc."); }
    OSString *newProductString() const override { return OSString::withCString("Trackpad"); }
    OSString *newSerialNumberString() const override { return OSString::withCString("Anathema"); }
    OSNumber *newVendorIDNumber() const override { return OSNumber::withNumber(AppleTrackpad::kVendor, 32); }
    OSNumber *newProductIDNumber() const override { return OSNumber::withNumber(AppleTrackpad::kProduct, 32); }
    OSNumber *newVersionNumber() const override { return OSNumber::withNumber(0x804, 32); }
    OSNumber *newLocationIDNumber() const override { return OSNumber::withNumber(location, 32); }
    OSNumber *newPrimaryUsagePageNumber() const override { return OSNumber::withNumber(kHIDPage_GenericDesktop, 32); }
    OSNumber *newPrimaryUsageNumber() const override { return OSNumber::withNumber(kHIDUsage_GD_Mouse, 32); }

    IOReturn setReport(IOMemoryDescriptor *report, IOHIDReportType type, IOOptionBits options = 0) override {
        const uint8_t id = options & 0xff;
        uint8_t b[2] = {};
        if (!report || report->prepare() != kIOReturnSuccess) return kIOReturnBadArgument;
        const bool whole = report->readBytes(0, b, 2) == 2;
        report->complete();
        if (id == 1 || (id == 2 && type == kIOHIDReportTypeFeature)) {
            if (!whole) return kIOReturnBadArgument;
            if (id == 1) { asked = b[1]; return kIOReturnSuccess; }
            if (on != (b[1] != 0)) {
                on = b[1] != 0;
                switched = true;
                IOLog(TRACKPAD_LOG "multitouch %s\n", b[1] ? "on" : "off");
                fingers(device);
            }
            return kIOReturnSuccess;
        }
        // click strength and the like: this pad has none of it, and "yes" would be a lie
        const uint32_t bit = 1u << (id & 31);
        if (!(refused & bit)) { refused |= bit; IOLog(TRACKPAD_LOG "report %u (type %d) refused, no such setting here\n", id, (int)type); }
        return kIOReturnUnsupported;
    }
    IOReturn getReport(IOMemoryDescriptor *report, IOHIDReportType, IOOptionBits options = 0) override {
        const uint8_t id = options & 0xff;
        uint8_t out[AppleTrackpad::kFeatureMax];
        const size_t n = id == 1 ? mt.answer(asked, out) : mt.feature(id, out);
        if (!n || !report) return kIOReturnUnsupported;
        report->writeBytes(0, out, n);
        return kIOReturnSuccess;
    }
    void emit(const AppleTrackpad::Reports &r) {
        for (unsigned i = 0; on && i < r.count; ++i) {
            IOBufferMemoryDescriptor *d = IOBufferMemoryDescriptor::withBytes(r.bytes[i], r.length[i], kIODirectionOut);
            if (d) { handleReport(d, kIOHIDReportTypeInput, 0); d->release(); }
        }
    }
    // with multitouch off nobody hears of a lift: without this the finger is there again when it comes back on
    void news() { if (on && switched) { switched = false; reset(); } }
    void feed(const uint8_t *p, size_t n) {
        news();
        if (assembler.take(mt.pad, p, n, nowTicks())) track.take(assembler.frame, tell());
    }
    // the same for a pad whose reports are no HID reports
    void take(const TouchFrame &f) { news(); track.take(f, tell()); }
    // it was read, and had nothing new (repeats: only what it said last). Only then may a rest or a lost lift be guessed at:
    // a report that waits behind a late interrupt is no lost one
    void nothing(bool repeats, bool gone) { news(); track.nothing(nowTicks(), repeats, gone, tell()); }
    void reset() { assembler.missing = 0; track.reset(tell()); }
    struct Tell {
        TRACKPAD_CLASS *to;
        void operator()(const TouchFrame &f) const {
            AppleTrackpad::Reports r;
            to->mt.convert(f, r);
            to->emit(r);
        }
    };
    Tell tell() { return {this}; }
};
TRACKPAD_WITH(OSDefineMetaClassAndStructors, TRACKPAD_CLASS, IOHIDDevice)
