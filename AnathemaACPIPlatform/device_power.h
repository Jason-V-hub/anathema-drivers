// What a driver is told about the _PSx method it asked for. No IOKit and no ACPICA in here: tests/device_power_test.cpp.
#pragma once

enum DevicePower { kPowerDone, kPowerNoSuchState, kPowerUnsupported, kPowerFailed };

// `there`: the device has a method _PS<state>; `ok`: it ran to its end (`run` is called only when it is there).
// A device that has none for state 0 is simply on (ACPI specification 7.3); any other state it can't be put into.
template <class There, class Run> DevicePower devicePower(unsigned state, There there, Run run) {
    if (state > 3) return kPowerNoSuchState;
    if (!there(state)) return state == 0 ? kPowerDone : kPowerUnsupported;
    return run(state) ? kPowerDone : kPowerFailed;
}

// When the methods of a PCI function run. Its node in the namespace has a power request of its own, which comes in no
// fixed order with the function's driver: on an OptiPlex 3040 _PS3 of the USB controller could run while the USB driver
// still worked with it. So they follow the PCI device instead, as FreeBSD's acpi_pci.c and IOPCIFamily do it: _PS3 when
// the device has reached its state 0 (its driver is done and the PCI power register is written), _PS0 before the device
// leaves it. `off`: _PS3 was the last to run. Gives the number of the method, or -1 for none.
inline int pciPowerMethod(bool before, unsigned long state, bool off) {
    if (before) return state != 0 && off ? 0 : -1;
    return state == 0 && !off ? 3 : -1;
}
