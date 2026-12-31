// host test: g++ -std=gnu++17 -Wall -o t device_power_test.cpp && ./t
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "../device_power.h"
int main() {
    int ran = 0;
    auto all = [](unsigned) { return true; };
    auto none = [](unsigned) { return false; };
    auto good = [&](unsigned) { ran++; return true; };
    auto bad = [&](unsigned) { ran++; return false; };
    for (unsigned s = 0; s < 4; s++) assert(devicePower(s, all, good) == kPowerDone);
    assert(ran == 4);
    for (unsigned s = 0; s < 4; s++) assert(devicePower(s, all, bad) == kPowerFailed);      // was reported as success
    ran = 0;
    assert(devicePower(0, none, bad) == kPowerDone);
    for (unsigned s = 1; s < 4; s++) assert(devicePower(s, none, bad) == kPowerUnsupported);
    assert(devicePower(4, all, good) == kPowerNoSuchState && devicePower(~0u, all, good) == kPowerNoSuchState);
    assert(ran == 0);
    // a PCI device going down: nothing before its driver is done, then _PS3, once
    assert(pciPowerMethod(true, 0, false) == -1 && pciPowerMethod(false, 0, false) == 3 && pciPowerMethod(false, 0, true) == -1);
    // going up, to doze, on or paused: _PS0 before the driver touches it, not after, and only if _PS3 ran
    for (unsigned long s = 1; s < 4; s++)
        assert(pciPowerMethod(true, s, true) == 0 && pciPowerMethod(false, s, true) == -1 && pciPowerMethod(true, s, false) == -1 && pciPowerMethod(false, s, false) == -1);
    puts("device_power: ok");
}
