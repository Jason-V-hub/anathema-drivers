/* SPDX-License-Identifier: MIT */
/* Compiled with amdgpu's flags for the Linux host test only. */
#include "amdgpu.h"
#include "amdgpu_discovery.h"

extern int discovery_requests;
static struct amdgpu_device gpu;
static struct pci_dev pci;
static struct device dev;
static const uint8_t *table;
static unsigned int ready, size_reads, copies, unexpected;
enum { VRAM_MB = 512 };

/* Supply the two reads at the start of amdgpu_discovery_read_binary_from_mem. */
uint32_t __wrap_amdgpu_device_rreg(struct amdgpu_device *adev, uint32_t reg, uint32_t flags)
{
	if (adev == &gpu && !flags) {
		if (reg == 0x16061) { ready++; return 0x80000000; } /* MP0_SMN_C2PMSG_33 */
		if (reg == 0xde3) { size_reads++; return VRAM_MB; } /* RCC_CONFIG_MEMSIZE */
	}
	unexpected++;
	return 0;
}

void __wrap_amdgpu_device_vram_access(struct amdgpu_device *adev, loff_t pos, void *data, size_t n, bool write)
{
	if (adev != &gpu || write || pos != (VRAM_MB << 20) - DISCOVERY_TMR_OFFSET || n != DISCOVERY_TMR_SIZE) {
		unexpected++;
		return;
	}
	copies++;
	memcpy(data, table, n);
}

static unsigned int triple(unsigned int v)
{
	return (IP_VERSION_MAJ(v) << 16) | (IP_VERSION_MIN(v) << 8) | IP_VERSION_REV(v);
}

#define CHECK(c) do { if (!(c)) { printf("discovery comparison failed at %d: %s\n", __LINE__, #c); return 1; } } while (0)

int amd_discovery_test(const uint8_t *input, size_t n, unsigned int gc, unsigned int sdma, int apu)
{
	struct amdgpu_ip_block *copy = &gpu.ip_blocks[6];

	CHECK(n == DISCOVERY_TMR_SIZE);
	table = input;
	gpu.dev = &dev;
	gpu.pdev = &pci;
	gpu.asic_type = CHIP_IP_DISCOVERY;
	gpu.firmware.load_type = AMDGPU_FW_LOAD_PSP;
	amdgpu_dc = 0;
	CHECK(!amdgpu_discovery_set_ip_blocks(&gpu));
	CHECK(!!(gpu.flags & AMD_IS_APU) == apu);
	CHECK(triple(amdgpu_ip_version(&gpu, GC_HWIP, 0)) == gc);
	CHECK(triple(amdgpu_ip_version(&gpu, SDMA0_HWIP, 0)) == sdma);

	/* Slots used by the stage masks. Descriptor versions can differ from IP revisions. */
	CHECK(gpu.num_ip_blocks == (apu ? 9 : 10));
	CHECK(gpu.ip_blocks[5].version->type == AMD_IP_BLOCK_TYPE_GFX);
	CHECK(!strcmp(gpu.ip_blocks[5].version->funcs->name, apu ? "gfx_v10_0" : "gfx_v11_0"));
	CHECK(copy->version->type == AMD_IP_BLOCK_TYPE_SDMA);
	CHECK(!strcmp(copy->version->funcs->name, apu ? "sdma_v5_2" : "sdma_v6_0"));
	CHECK(apu || gpu.ip_blocks[9].version->type == AMD_IP_BLOCK_TYPE_MES);

	/* Call just the selected SDMA block's early_init. The host checks the name and supplies no file. */
	CHECK(!discovery_requests);
	CHECK(copy->version->funcs->early_init != NULL);
	CHECK(copy->version->funcs->early_init(copy) == -ENODEV);
	CHECK(discovery_requests == 1);
	CHECK(!gpu.sdma.instance[0].fw && !copy->status.sw && !copy->status.hw);
	CHECK(ready == 1 && size_reads == 1 && copies == 1 && !unexpected);
	return 0;
}
