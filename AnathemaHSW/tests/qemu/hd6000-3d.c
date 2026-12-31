/*
 * The render engine alone of an Intel HD 6000 (8086:1626), as tests/bdw_sim.h imagines it, for loading, unloading, sleep and faults of our kext in macOS. No display, no real shader runs,
 * and it knows only what the driver's authors knew: that a real chip does the same it can't show.
 * -device hd6000-3d. QOM: "plant" (write: none, frozen, never, hang, odd=N, readonly, skip), "said" (read: what it has seen).
 * SPDX-License-Identifier: MIT
 */
#include "qemu/osdep.h"
#include "qemu/module.h"
#include "qemu/units.h"
#include "qemu/timer.h"
#include "qapi/error.h"
#include "hw/pci/pci_device.h"
#include "system/address-spaces.h"
#include "system/memory.h"
#include "migration/vmstate.h"
#include "sim.h"

#define TYPE_HD6000_3D "hd6000-3d"
OBJECT_DECLARE_SIMPLE_TYPE(Hd6000State, HD6000_3D)
struct Hd6000State { PCIDevice pci; MemoryRegion bar, gtt, aperture; void *sim; char *first; unsigned written; };

static uint32_t *ram(void *of, uint64_t bus)
{
    PCIDevice *d = of;
    hwaddr at, len = 4096;
    RCU_READ_LOCK_GUARD();
    MemoryRegion *mr = address_space_translate(pci_get_address_space(d), bus, &at, &len, true, MEMTXATTRS_UNSPECIFIED);
    if (len < 4096 || !memory_region_is_ram(mr) || memory_region_is_rom(mr)) return NULL;
    memory_region_set_dirty(mr, at, 4096);
    return (uint32_t *)((char *)memory_region_get_ram_ptr(mr) + at);
}
static uint64_t rd(void *o, hwaddr a, unsigned n) { Hd6000State *s = o; return bdwRead(s->sim, a, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL)); }
static void wr(void *o, hwaddr a, uint64_t v, unsigned n) { Hd6000State *s = o; s->written++; bdwWrite(s->sim, a, v, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL)); }
static const MemoryRegionOps ops = { .read = rd, .write = wr, .endianness = DEVICE_LITTLE_ENDIAN, .valid = { 4, 4 }, .impl = { 4, 4 } };
static uint64_t none(void *o, hwaddr a, unsigned n) { return ~0ull; }
static void nothing(void *o, hwaddr a, uint64_t v, unsigned n) { }
static const MemoryRegionOps empty = { .read = none, .write = nothing, .endianness = DEVICE_LITTLE_ENDIAN };

static void realize(PCIDevice *d, Error **errp)
{
    Hd6000State *s = HD6000_3D(d);
    memory_region_init(&s->bar, OBJECT(d), "hd6000-3d", 16 * MiB);
    MemoryRegion *regs = g_new0(MemoryRegion, 1);
    memory_region_init_io(regs, OBJECT(d), &ops, s, "hd6000-3d-regs", 8 * MiB);
    memory_region_add_subregion(&s->bar, 0, regs);
    if (!memory_region_init_ram_flags_nomigrate(&s->gtt, OBJECT(d), "hd6000-3d-gtt", 8 * MiB, 0, errp)) return;    /* memory: half a million entries, each an exit otherwise */
    memory_region_add_subregion(&s->bar, 8 * MiB, &s->gtt);
    memory_region_init_io(&s->aperture, OBJECT(d), &empty, s, "hd6000-3d-aperture", 256 * MiB);
    pci_register_bar(d, 0, PCI_BASE_ADDRESS_MEM_TYPE_64, &s->bar);
    pci_register_bar(d, 2, PCI_BASE_ADDRESS_MEM_TYPE_64 | PCI_BASE_ADDRESS_MEM_PREFETCH, &s->aperture);
    d->config[PCI_INTERRUPT_PIN] = 1;
    s->sim = bdwNew(memory_region_get_ram_ptr(&s->gtt), ram, s);
    if (s->first) bdwFault(s->sim, s->first);                      /* -device hd6000-3d,plant=readonly */
}
static void gone(PCIDevice *d) { Hd6000State *s = HD6000_3D(d); bdwEnd(s->sim); s->sim = NULL; }
static void again(DeviceState *d) { Hd6000State *s = HD6000_3D(d); if (s->sim) { bdwPower(s->sim); memset(memory_region_get_ram_ptr(&s->gtt), 0, 8 * MiB); } }
static char *said(Object *o, Error **e)
{
    Hd6000State *s = HD6000_3D(o);
    char b[400] = "not there";
    uint64_t sum = 0;
    if (!s->sim) return g_strdup(b);
    bdwSaid(s->sim, b, sizeof b);
    const uint64_t *g = memory_region_get_ram_ptr(&s->gtt);         /* the table is memory, its writes aren't seen one by one: its sum, and all writes to registers */
    for (int i = 0; i < 1 * MiB; i++) sum = sum * 31 + g[i];
    return g_strdup_printf("%s written %u table %016" PRIx64, b, s->written, sum);
}
static void plant(Object *o, const char *v, Error **e) { Hd6000State *s = HD6000_3D(o); if (s->sim) bdwFault(s->sim, v); else { g_free(s->first); s->first = g_strdup(v); } }
static const VMStateDescription kept = { .name = TYPE_HD6000_3D, .unmigratable = 1 };
static void init(ObjectClass *c, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(c);
    PCIDeviceClass *k = PCI_DEVICE_CLASS(c);
    k->realize = realize; k->exit = gone;
    k->vendor_id = PCI_VENDOR_ID_INTEL; k->device_id = 0x1626; k->revision = 9; k->class_id = PCI_CLASS_DISPLAY_OTHER;
    device_class_set_legacy_reset(dc, again);
    dc->vmsd = &kept; dc->desc = "Intel HD 6000, render engine only (tests of AnathemaBDW)";
    object_class_property_add_str(c, "said", said, NULL);
    object_class_property_add_str(c, "plant", NULL, plant);
}
static const TypeInfo info = { .name = TYPE_HD6000_3D, .parent = TYPE_PCI_DEVICE, .instance_size = sizeof(Hd6000State), .class_init = init,
    .interfaces = (const InterfaceInfo[]) { { INTERFACE_CONVENTIONAL_PCI_DEVICE }, { } } };
/* The same chip under a class that isn't a display's: macOS' own IOGraphicsFamily sits on every display card and panics when one is ended, with or without a driver of ours. Here only AnathemaBDW is on it */
static void plain(ObjectClass *c, const void *data) { PCI_DEVICE_CLASS(c)->class_id = PCI_CLASS_OTHERS; }
static const TypeInfo other = { .name = TYPE_HD6000_3D "-plain", .parent = TYPE_HD6000_3D, .class_init = plain };
static void types(void) { type_register_static(&info); type_register_static(&other); }
type_init(types)
