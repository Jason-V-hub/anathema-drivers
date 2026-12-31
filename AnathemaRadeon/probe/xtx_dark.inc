// SPDX-License-Identifier: MIT
// Read-only P0 diagnostic. Never a substitute for checking the live driver
// binding and reset epoch on both sides of any later hardware operation.
#include "../scanout/xtx_offscreen.h"

constexpr UInt32 xtxHub = 0x1a000, xtxDcn = 0x34c0;
constexpr UInt32 xtxGuardWords = xtxHub + XTX_FB_TOP + 1;

// Check addresses without probing BAR sizes or enabling memory decoding.
// The observed board has a 64-bit BAR0 and a 32-bit register BAR5.
constexpr UInt32 xtxVgaId = 0x11111234; // QEMU standard VGA, 32-bit BAR0
bool xtxPciRange(IOService *provider, UInt32 identity, unsigned offset, uint64_t expected)
{
	auto pci = OSDynamicCast(IOPCIDevice, provider);
	if (!pci || !expected || pci->configRead32(0) != identity) return false;
	if (identity == 0x744c1002 &&
	    (pci->configRead32(8) != 0x030000c8 || pci->configRead32(0x2c) != 0x79011eae)) return false;
	UInt32 command = pci->configRead32(4);
	if (command == ~0u || !(command & 2)) return false;
	UInt32 low = pci->configRead32(offset);
	if (identity == xtxVgaId) {
		return offset == 0x10 && low == (expected | 8u) && !(expected & 15u) &&
		       pci->configRead32(offset) == low && pci->configRead32(0) == identity &&
		       pci->configRead32(4) == command;
	}
	if ((low & 7u) != (offset == 0x10 ? 4u : 0u)) return false;
	UInt32 high = offset == 0x10 ? pci->configRead32(offset+4) : 0;
	if (high == ~0u || (uint64_t(high)<<32 | (low & ~15u)) != expected) return false;
	return pci->configRead32(offset) == low &&
	       (offset != 0x10 || pci->configRead32(offset+4) == high) && pci->configRead32(0) == identity;
}

struct XtxRanges {
	IOService *pci;
	uint64_t aperture, registers;
	bool vga;
	bool current() const {
		return xtxBoard(pci) && xtxPciRange(pci, 0x744c1002, 0x10, aperture) &&
		       xtxPciRange(pci, 0x744c1002, 0x24, registers);
	}
};

int xtxRegister(void *ctx, uint32_t word, uint32_t *out)
{
	if (word >= static_cast<Regs *>(ctx)->dwords) return 0;
	*out = rd(ctx, word);
	return 1;
}

// Check containment, not just non-overlap with the discrete card.
// This is evidence for the boot framebuffer, not ownership after handoff.
struct XtxDesktop {
	uint64_t base, bytes, row, height, width, depth, offset;
};

const char *xtxBootOwner(uint64_t phys, uint64_t span, XtxDesktop &desktop, bool vga)
{
	auto matching = IOService::serviceMatching("IOPCIDevice");
	if (!matching) return "registry-unavailable";
	auto it = IOService::getMatchingServices(matching);
	matching->release();
	if (!it) return "registry-unavailable";
	unsigned devices = 0, bars = 0;
	bool live = false;
	while (auto object = it->getNextObject()) {
		auto gpu = OSDynamicCast(IOService, object);
		if (!gpu) continue;
		auto matches = [gpu](const char *key, UInt32 expected) {
			auto data = OSDynamicCast(OSData, gpu->getProperty(key));
			UInt32 value;
			if (!data || data->getLength() != sizeof(value)) return false;
			memcpy(&value, data->getBytesNoCopy(), sizeof(value));
			return value == expected;
		};
		const UInt32 id = vga ? xtxVgaId : 0x13c01002;
		if (!matches("vendor-id", id & 0xffff) || !matches("device-id", id >> 16) ||
		    !matches("class-code", 0x030000)) continue;
		++devices;
		for (UInt32 i=0; i<gpu->getDeviceMemoryCount(); ++i) {
			auto m = gpu->getDeviceMemoryWithIndex(i);
			if (!m || (m->getTag() & 0xff) != 0x10) continue;
			++bars;
			desktop.base = m->getPhysicalAddress();
			desktop.bytes = m->getLength();
			live = xtxPciRange(gpu, id, 0x10, desktop.base);
			// Match the observed WideLab BAR, not arbitrary emulated video.
			if (vga && (desktop.base != 0x80000000ULL || desktop.bytes != (16ULL << 20)))
				live = false;
		}
	}
	bool valid = it->isValid();
	it->release();
	uint64_t end;
	if (!valid) return "registry-changed";
	if (!devices) return vga ? "vga-absent" : "apu-absent";
	if (devices != 1 || bars != 1 || !desktop.base || !desktop.bytes) return vga ? "vga-ambiguous" : "apu-ambiguous";
	if (!live) return vga ? "vga-bar-stale" : "apu-bar-stale";
	if (!span || xtx_guard_within(desktop.base, desktop.bytes, phys, span, &end) != 1)
		return vga ? "picture-outside-vga" : "picture-outside-apu";
	return nullptr;
}

const char *xtxSample(Regs &regs, const xtx_guard_regs &io, uint32_t mb, xtx_offscreen_sample &s, XtxDesktop &desktop, bool vga)
{
	PE_Video v{};
	uint64_t picture, bytes;
	if (PE_current_console(&v) || !v.v_rowBytes || !v.v_height ||
	    __builtin_mul_overflow(v.v_rowBytes, v.v_height, &picture) ||
	    __builtin_add_overflow(v.v_offset, v.v_length > picture ? v.v_length : picture, &bytes))
		return "console-unknown";
	// The low bits are console flags. Refuse a kernel virtual address.
	uint64_t phys = uint64_t(v.v_baseAddr) & ~uint64_t(3);
	if (!phys || phys >= 0xffff800000000000ULL) return "console-unknown";
	xtx_guard_memory mem{uint64_t(mb) << 20, regs.bar0mem->getPhysicalAddress(),
	                      regs.bar0mem->getLength(), phys, bytes};
	desktop.row = v.v_rowBytes;
	desktop.height = v.v_height;
	desktop.width = v.v_width;
	desktop.depth = v.v_depth;
	desktop.offset = v.v_offset;
	uint64_t end;
	if (const char *issue = xtxBootOwner(phys, bytes, desktop, vga)) return issue;
	if (xtx_guard_within(mem.bar0, mem.bar0_bytes, desktop.base, desktop.bytes, &end) != 0)
		return "bars-overlap";
	return xtx_offscreen_issue(&s, &io, &mem);
}

// Publish only a complete control set from the sample that refused blanking.
// No additional register reads and no inference about clocks or reset epoch.
const char *xtxReportGuard(IOService *service, const char *issue, const xtx_offscreen_sample &sample, unsigned pass)
{
	if (!strcmp(issue, "blank-status-only")) {
		const auto &c = sample.controls;
		char text[128];
		snprintf(text, sizeof(text), "sample=%u hubp=%08x,%08x,%08x,%08x otg=%08x,%08x,%08x,%08x",
		         pass, c.hubp[0], c.hubp[1], c.hubp[2], c.hubp[3],
		         c.otg[0], c.otg[1], c.otg[2], c.otg[3]);
		service->setProperty("BlankingSnapshot", text);
	}
	return issue;
}

const char *xtxDark(IOService *service, Regs &regs, const rp_result &res, uint32_t mb, uint32_t msg, const XtxRanges &ranges)
{
	// Require independently observed segment bases before the first display read.
	unsigned dcn = 0, hub = 0;
	for (int i = 0; i < res.count; ++i) {
		const auto &b = res.block[i];
		if (b.hw_id == 271 && (b.instance || b.num_base < 3 || b.base2 != xtxDcn || ++dcn > 1))
			return "unexpected-dcn";
		if (b.hw_id == 34 && (b.instance || !b.num_base || b.base0 != xtxHub || ++hub > 1))
			return "unexpected-mmhub";
	}
	if (!dcn || !hub || regs.dwords < xtxGuardWords) return "missing-segment";
	xtx_guard_regs io{xtxRegister, &regs, uint64_t(regs.dwords)*4, xtxDcn, xtxHub};
	xtx_offscreen_sample a{}, b{};
	XtxDesktop first{}, last{};
	if (!ranges.current() || regs.bar0mem->getPhysicalAddress() != ranges.aperture) return "board-changed";
	if (const char *issue = xtxSample(regs, io, mb, a, first, ranges.vga))
		return xtxReportGuard(service, issue, a, 1);
	IOSleep(20);
	if (!ranges.current() || regs.bar0mem->getPhysicalAddress() != ranges.aperture) return "board-changed";
	if (rd(&regs, RP_mmRCC_CONFIG_MEMSIZE) != mb || rd(&regs, RP_mmMP0_SMN_C2PMSG_33) != msg)
		return "status-changed";
	if (const char *issue = xtxSample(regs, io, mb, b, last, ranges.vga))
		return xtxReportGuard(service, issue, b, 2);
	if (rd(&regs, RP_mmRCC_CONFIG_MEMSIZE) != mb || rd(&regs, RP_mmMP0_SMN_C2PMSG_33) != msg ||
	    first.base != last.base || first.bytes != last.bytes || first.row != last.row ||
	    first.height != last.height || first.width != last.width || first.depth != last.depth ||
	    first.offset != last.offset || !xtx_offscreen_stable(&a, &b)) return "changed";
	return ranges.current() ? "idle-samples-only" : "board-changed";
}
