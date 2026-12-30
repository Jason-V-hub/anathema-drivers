/*
 * The render engine of tests/bdw_sim.h laid over another simulated HD 6000 that has a display and no engine: both drivers find one card.
 * -device bdw-hd6000,id=igd,... -device bdw-engine[,card=igd][,plant=FAULT[,at=REGISTER]][,lpc=0x9cc3]
 * It takes the engine's registers in the card's first BAR and reads the card's global table through that BAR. It knows nothing else about the other device.
 * FAULT: sim.cpp's bdwFault, or "mac": the whole machine stands still, as after a read that no chip answers; "mac-shader": the same as soon as a client's first shader ran. at=: from the first write to that register on, else from the start. Unlike hd6000-3d's
 * it comes back with every reset of the machine: the chip has the fault, not the moment. QOM "said": what was seen, and "acted N": how often the driver met the fault. acted 0: it was no test of it.
 * SPDX-License-Identifier: MIT
 */
#include "qemu/osdep.h"
#include "qemu/module.h"
#include "qemu/units.h"
#include "qemu/timer.h"
#include "qapi/error.h"
#include "hw/pci/pci_device.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/sysbus.h"
#include "system/address-spaces.h"
#include "system/memory.h"
#include "system/reset.h"
#include "system/runstate.h"
#include "sim.h"

#define TYPE_BDW_ENGINE "bdw-engine"
OBJECT_DECLARE_SIMPLE_TYPE(BdwEngine, BDW_ENGINE)
typedef struct { BdwEngine *e; MemoryRegion mr; uint32_t at; } Part;
struct BdwEngine { DeviceState dev; PCIDevice *card; AddressSpace bar; MemoryRegion window; Part part[4]; void *sim; char *name, *plant; uint32_t at, lpc; bool on, filled; unsigned written, stood; };
static const struct { uint32_t at, len; } parts[4] = { { 0x2000, 0x3e000 }, { 0x130044, 4 }, { 0x13805c, 4 }, { BDW_RP_STATE_CAP, 4 } };

static uint32_t *ram(void *of, uint64_t bus)
{
    BdwEngine *s = of;
    hwaddr at, len = 4096;
    RCU_READ_LOCK_GUARD();
    MemoryRegion *mr = address_space_translate(pci_get_address_space(s->card), bus, &at, &len, true, MEMTXATTRS_UNSPECIFIED);
    if (len < 4096 || !memory_region_is_ram(mr) || memory_region_is_rom(mr)) return NULL;
    memory_region_set_dirty(mr, at, 4096);
    return (uint32_t *)((char *)memory_region_get_ram_ptr(mr) + at);
}
static uint64_t entry(void *of, uint32_t n)
{
    BdwEngine *s = of;
    uint64_t v = 0;
    address_space_read(&s->bar, n * 8ull, MEMTXATTRS_UNSPECIFIED, &v, 8);
    return le64_to_cpu(v);
}
/* The firmware leaves the whole table filled. The display's model leaves entries empty; on the chip none is, and the last names the first page (seen 2026-12-29).
 * At the first look at the engine, not at the reset: the card's own reset comes after ours and empties the table again. */
static void fill(BdwEngine *s)
{
    const uint64_t v = cpu_to_le64(BDW_FOUND_ENTRY);
    if (s->filled) return;
    s->filled = true;
    for (uint32_t n = 0; n < 1 * MiB; n++) if (!(entry(s, n) & 1)) address_space_write(&s->bar, n * 8ull, MEMTXATTRS_UNSPECIFIED, &v, 8);
}
static void begin(BdwEngine *s)
{
    if (s->on || !s->plant || !strcmp(s->plant, "none") || (!strcmp(s->plant, "mac-shader") && !bdwShader(s->sim))) return;
    s->on = true;
    fprintf(stderr, "bdw-engine: fault '%s' from here on\n", s->plant);
    if (strncmp(s->plant, "mac", 3)) { bdwFault(s->sim, s->plant); return; }
    s->stood++;
    qemu_system_vmstop_request_prepare();
    qemu_system_vmstop_request(RUN_STATE_PAUSED);
}
static void shader(BdwEngine *s) { if (!s->on && s->plant && !strcmp(s->plant, "mac-shader")) begin(s); }
static uint64_t rd(void *o, hwaddr a, unsigned n) { Part *p = o; fill(p->e); uint32_t v = bdwRead(p->e->sim, p->at + a, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL)); shader(p->e); return v; }
static void wr(void *o, hwaddr a, uint64_t v, unsigned n)
{
    Part *p = o; BdwEngine *s = p->e;
    fill(s);
    s->written++;
    if (s->at && p->at + a == s->at) begin(s);
    bdwWrite(s->sim, p->at + a, v, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL)); shader(s);
}
static const MemoryRegionOps ops = { .read = rd, .write = wr, .endianness = DEVICE_LITTLE_ENDIAN, .valid = { 4, 4 }, .impl = { 4, 4 } };
static void again(void *o) { BdwEngine *s = o; bdwPower(s->sim); s->filled = false; s->on = false; if (!s->at) begin(s); }
static void realize(DeviceState *d, Error **errp)
{
    BdwEngine *s = BDW_ENGINE(d);
    DeviceState *c = qdev_find_recursive(sysbus_get_default(), s->name ? s->name : "igd");
    if (!c || !object_dynamic_cast(OBJECT(c), TYPE_PCI_DEVICE) || !PCI_DEVICE(c)->io_regions[0].memory) { error_setg(errp, "bdw-engine: no card '%s' with a first BAR before it", s->name ? s->name : "igd"); return; }
    s->card = PCI_DEVICE(c);
    MemoryRegion *bar = s->card->io_regions[0].memory;
    if (memory_region_size(bar) != 16 * MiB) { error_setg(errp, "bdw-engine: the card's first BAR isn't 16 MB"); return; }
    s->sim = bdwNew(NULL, ram, s);
    bdwTable(s->sim, entry);
    /* An alias of the table alone. The BAR as the root of its own space counts from where the guest has placed it, and QEMU takes an alias of a whole region for the region itself */
    memory_region_init_alias(&s->window, OBJECT(d), "bdw-engine-table", bar, 8 * MiB, 8 * MiB);
    address_space_init(&s->bar, &s->window, "bdw-engine-table");
    for (int i = 0; i < 4; i++) {
        s->part[i].e = s; s->part[i].at = parts[i].at;
        memory_region_init_io(&s->part[i].mr, OBJECT(d), &ops, &s->part[i], "bdw-engine", parts[i].len);
        memory_region_add_subregion_overlap(bar, parts[i].at, &s->part[i].mr, 10);
    }
    if (s->lpc) {                                                   /* the chipset's number decides which backlight our display driver drives */
        PCIDevice *l = pci_find_device(pci_get_bus(s->card), 0, PCI_DEVFN(0x1f, 0));
        if (!l) { error_setg(errp, "bdw-engine: no chipset at 1f.0"); return; }
        pci_set_word(l->config + PCI_DEVICE_ID, s->lpc);
    }
    qemu_register_reset(again, s);
}
static char *said(Object *o, Error **e)
{
    BdwEngine *s = BDW_ENGINE(o);
    char b[400] = "not there";
    if (s->sim) bdwSaid(s->sim, b, sizeof b);
    return g_strdup_printf("%s written %u fault %s %s acted %u", b, s->written, s->plant ? s->plant : "none", s->on ? "on" : "off", s->sim ? bdwActed(s->sim) + s->stood : 0);
}
static void plant(Object *o, const char *v, Error **e)
{
    BdwEngine *s = BDW_ENGINE(o);
    g_free(s->plant); s->plant = g_strdup(v); s->on = false;
    if (s->sim) { bdwFault(s->sim, "none"); if (!s->at) begin(s); }
}
static const Property props[] = { DEFINE_PROP_STRING("card", BdwEngine, name), DEFINE_PROP_UINT32("at", BdwEngine, at, 0), DEFINE_PROP_UINT32("lpc", BdwEngine, lpc, 0) };
static void init(ObjectClass *c, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(c);
    dc->realize = realize; dc->hotpluggable = false; dc->user_creatable = true;
    dc->desc = "The render engine of an Intel HD 6000 over another simulated one (tests of AnathemaBDW beside AnathemaFB)";
    device_class_set_props(dc, props);
    object_class_property_add_str(c, "said", said, NULL);
    object_class_property_add_str(c, "plant", NULL, plant);
}
static const TypeInfo info = { .name = TYPE_BDW_ENGINE, .parent = TYPE_DEVICE, .instance_size = sizeof(BdwEngine), .class_init = init };
static void types(void) { type_register_static(&info); }
type_init(types)
