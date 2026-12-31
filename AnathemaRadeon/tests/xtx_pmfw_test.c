/* SPDX-License-Identifier: MIT */
/* Standalone Linux host test. All device reads and writes are intercepted.
 * No image files, live MMIO, device addresses or GPU memory. */
#include "amdgpu.h"
#include "amdgpu_smu.h"
#include "atomfirmware.h"
#include "smu13_driver_if_v13_0_0.h"
#include "smu_v13_0_0_pptable.h"

int xkpi_init(int);
extern void smu_v13_0_0_set_ppt_funcs(struct smu_context *);
#define CHECK(c) do { if (!(c)) { printf("PMFW model failed at %d: %s\n", __LINE__, #c); return 1; } } while (0)

static struct smu_context combo_smu;
static struct smu_13_0_0_powerplay_table reply;
static struct device dev;
static unsigned unexpected;

enum { PM_BYTES = 0x4000, PM_MSG = 0x16282, PM_ARG = 0x16292, PM_RESP = 0x1629a };
struct pm_buffer {
	u8 before[64], data[PM_BYTES], after[64];
};
static struct {
	struct amdgpu_device device;
	struct pm_buffer driver, combo, incoming, sentinels;
	struct {
		u8 before[64];
		PPTable_t table;
		u8 after[64];
	} parsed;
	unsigned before, after, writes, invalidations, diagnostics, fresh;
	u32 reply, previous;
} pm;

u32 __wrap_amdgpu_device_rreg(struct amdgpu_device *adev, u32 reg, u32 flags)
{
	if (adev != &pm.device || flags) goto bad;
	if (reg == PM_RESP) {
		if (!pm.writes && ++pm.before <= 20) return pm.previous;
		if (pm.writes == 3 && ++pm.after <= 20)
			return pm.after == 1 ? 0 : pm.reply;
	} else if ((reg == PM_MSG || reg == PM_ARG) && (pm.before == 20 || pm.after == 20)) {
		pm.diagnostics++;
		return reg == PM_MSG ? 0x12 : 1;
	}
bad:
	unexpected++;
	return 0;
}

void __wrap_amdgpu_device_wreg(struct amdgpu_device *adev, u32 reg, u32 value, u32 flags)
{
	/* First acknowledge the old result. Table 1, zero argument, then
	 * TransferTableSmu2Dram. Selector 3900 is not a mailbox argument. */
	const u32 port[] = {PM_RESP, PM_ARG, PM_MSG}, data[] = {0, 1, 0x12};
	if (adev != &pm.device || flags || pm.before != 1 || pm.after || pm.writes >= 3 ||
	    reg != port[pm.writes] || value != data[pm.writes]) {
		unexpected++;
		return;
	}
	pm.writes++;
}

static void pm_invalidate(struct amdgpu_device *adev, struct amdgpu_ring *ring)
{
	if (adev != &pm.device || ring || pm.invalidations++ ||
	    memcmp(&pm.combo, &pm.sentinels, sizeof(pm.combo))) {
		unexpected++;
		return;
	}
	if (adev->no_hw_access) return;
	/* The bytes become visible only after the new message completes. */
	if (pm.writes == 3 && pm.after == 2 && pm.reply == 1) {
		memcpy(pm.driver.data, pm.incoming.data, PM_BYTES);
		pm.fresh++;
	} else unexpected++;
}

static bool pm_parsed(bool updated)
{
	for (size_t i = 0; i < sizeof(pm.parsed.before); ++i)
		if (pm.parsed.before[i] != 0xa5 || pm.parsed.after[i] != 0xa5) return false;
	if (updated) return !memcmp(&pm.parsed.table, &reply.smc_pptable, sizeof(PPTable_t));
	for (size_t i = 0; i < sizeof(PPTable_t); ++i)
		if (((const u8 *)&pm.parsed.table)[i] != 0xa5) return false;
	return true;
}

static bool pm_complete(int rc)
{
	return !rc && !pm.device.no_hw_access && !unexpected && pm.before == 1 &&
	    pm.writes == 3 && pm.after == 2 && pm.reply == 1 &&
	    pm.invalidations == 1 && pm.fresh == 1;
}

/* Exercise the low-level API's no-access behavior separately. Some
 * revisions can report success and copy the old staging bytes without
 * issuing a mailbox request. Neither that return nor those bytes suffice. */
static int pm_suppressed(void)
{
	struct smu_context *smu = &combo_smu;
	struct smu_table_context *t = &smu->smu_table;
	pm.before = pm.after = pm.writes = pm.invalidations = pm.diagnostics = pm.fresh = 0;
	pm.combo = pm.sentinels;
	t->power_play_table = NULL;
	t->power_play_table_size = 0;
	memset(&pm.parsed, 0xa5, sizeof(pm.parsed));
	pm.device.no_hw_access = true;
	int rc = smu->ppt_funcs->setup_pptable(smu);
	CHECK(!pm.before && !pm.after && !pm.writes && !pm.fresh && !unexpected);
	CHECK(!memcmp(&pm.driver, &pm.incoming, sizeof(pm.driver)));
	CHECK(!pm_complete(rc) && pm_parsed(!rc));
	if (!rc) {
		CHECK(t->power_play_table == pm.combo.data);
		CHECK(!memcmp(&pm.combo, &pm.driver, sizeof(pm.combo)));
		printf("CPU PMFW: suppressed transport returned stale staging bytes, refused\n");
	} else {
		CHECK(!t->power_play_table && !t->power_play_table_size);
		CHECK(!memcmp(&pm.combo, &pm.sentinels, sizeof(pm.combo)));
	}
	pm.device.no_hw_access = false;
	return 0;
}

static int pm_transfer(u32 previous, u32 reply_code, int expected)
{
	struct smu_context *smu = &combo_smu;
	struct smu_table_context *t = &smu->smu_table;
	pm.before = pm.after = pm.writes = pm.invalidations = pm.diagnostics = pm.fresh = 0;
	pm.reply = reply_code;
	pm.previous = previous;
	pm.combo = pm.sentinels;
	memset(&pm.parsed, 0xa5, sizeof(pm.parsed));
	t->power_play_table = NULL;
	t->power_play_table_size = 0;
	CHECK(!unexpected && smu->smc_fw_state == SMU_FW_RUNTIME && !pm.device.no_hw_access);
	int rc = smu->ppt_funcs->setup_pptable(smu);
	printf("CPU PMFW: old=%#x next=%#x rc=%d polls=%u/%u writes=%u invalidates=%u fresh=%u unexpected=%u\n",
	    previous, reply_code, rc, pm.before, pm.after, pm.writes, pm.invalidations, pm.fresh, unexpected);
	CHECK(rc == expected && !unexpected && pm_complete(rc) == !expected);
	CHECK(pm_parsed(!expected));
	CHECK(pm.before == (previous ? 1 : 20) && pm.writes == (previous ? 3 : 0));
	CHECK(pm.after == (!previous ? 0 : reply_code ? 2 : 20));
	CHECK(pm.diagnostics == ((!previous || !reply_code) ? 2 : 0));
	CHECK(pm.invalidations == !expected && pm.fresh == !expected);
	CHECK(!memcmp(pm.driver.before, pm.sentinels.before, sizeof(pm.driver.before)));
	CHECK(!memcmp(pm.driver.after, pm.sentinels.after, sizeof(pm.driver.after)));
	if (expected) {
		CHECK(!t->power_play_table && !t->power_play_table_size);
		CHECK(!memcmp(&pm.combo, &pm.sentinels, sizeof(pm.combo)));
	} else {
		CHECK(t->power_play_table == pm.combo.data && t->power_play_table_size == sizeof(reply));
		CHECK(!memcmp(&pm.combo, &pm.incoming, sizeof(pm.combo)));
	}
	return 0;
}

int main(int argc, char **argv)
{
	const bool explicit_failure = argc == 2 && !strcmp(argv[1], "command-failed");
	if (argc != 1 && !explicit_failure) return 2;
	static u32 segments[8] = {0x16000};
	static const struct amdgpu_asic_funcs ops = { .invalidate_hdp = pm_invalidate };
	struct smu_context *smu = &combo_smu;
	struct smu_table_context *t = &smu->smu_table;
	_Static_assert(sizeof(reply) < PM_BYTES, "packed table is smaller than the transport");
	CHECK(!xkpi_init(0) && !unexpected && !smu->adev);
	pm.device.reg_offset[MP1_HWIP][0] = segments;
	pm.device.dev = &dev;
	pm.device.asic_funcs = &ops;
	pm.device.scpm_enabled = true; /* isolate the path without a ROM overlay */
	pm.device.usec_timeout = 1;
	smu->adev = &pm.device;
	smu_v13_0_0_set_ppt_funcs(smu);
	CHECK(smu->ppt_funcs && smu->ppt_funcs->setup_pptable);
	CHECK(smu->msg_reg == PM_MSG && smu->param_reg == PM_ARG && smu->resp_reg == PM_RESP);
	CHECK(smu->ppt_funcs->init_smc_tables && smu->ppt_funcs->fini_smc_tables);
	CHECK(!smu->ppt_funcs->init_smc_tables(smu));
	CHECK(t->tables[SMU_TABLE_COMBO_PPTABLE].size == PM_BYTES);
	CHECK(t->tables[SMU_TABLE_PPTABLE].size == sizeof(PPTable_t));
	CHECK(t->combo_pptable && t->driver_pptable);
	void *allocation = t->combo_pptable;
	void *parsed = t->driver_pptable;
	t->driver_pptable = &pm.parsed.table;
	t->combo_pptable = pm.combo.data;
	t->driver_table.cpu_addr = pm.driver.data;
	t->driver_table.size = PM_BYTES;
	t->boot_values.pp_table_id = 3900;
	mutex_init(&smu->message_lock);
	smu->smc_fw_state = SMU_FW_RUNTIME;
	memset(&pm.sentinels, 0x69, sizeof(pm.sentinels));
	pm.incoming = pm.driver = pm.sentinels;
	memset(&reply.smc_pptable.SkuTable, 0x37, sizeof(reply.smc_pptable.SkuTable));
	memset(&reply.smc_pptable.BoardTable, 0x51, sizeof(reply.smc_pptable.BoardTable));
	memcpy(pm.incoming.data, &reply, sizeof(reply));
	for (size_t i = sizeof(reply); i < PM_BYTES; ++i) pm.incoming.data[i] = (u8)(i ^ 0x73);
	CHECK(!pm_transfer(1, 1, 0));
	CHECK(!pm_suppressed());
	/* Reuse the successful staging buffer. A stale ready word and a
	 * previously valid payload cannot answer a second command. */
	CHECK(!pm_transfer(1, 0, -ETIME));
	CHECK(!pm_transfer(0, 1, -ETIME));
	CHECK(!pm_transfer(1, 0xfc, -EBUSY));
	CHECK(!pm_transfer(1, 0xfd, -EINVAL));
	CHECK(!pm_transfer(1, 0xfe, -EOPNOTSUPP));
	reply.smc_pptable.SkuTable.Version ^= 0x1234;
	memcpy(pm.incoming.data, &reply, sizeof(reply));
	pm.incoming.data[PM_BYTES-1] ^= 1;
	CHECK(!pm_transfer(1, 1, 0));
	/* The common SMU code latches a hang on -EREMOTEIO. Some
	 * compatibility headers give -EIO this same value. Exercise the
	 * two final statuses in fresh processes, never clear a latched fault. */
	printf("CPU PMFW: final=%#x EIO=%d EREMOTEIO=%d\n",
	    explicit_failure ? 0xff : 0xffffffffu, EIO, EREMOTEIO);
	if (explicit_failure) CHECK(!pm_transfer(1, 0xff, -EIO));
	else CHECK(!pm_transfer(1, 0xffffffff, -EREMOTEIO));
	if (explicit_failure && EIO != EREMOTEIO) {
		CHECK(smu->smc_fw_state == SMU_FW_RUNTIME);
		CHECK(!pm_transfer(1, 1, 0));
	} else {
		CHECK(smu->smc_fw_state == SMU_FW_HANG);
		/* A latched failure must not issue another command or publish cached bytes. */
		pm.before = pm.after = pm.writes = pm.invalidations = pm.diagnostics = pm.fresh = 0;
		CHECK(smu->ppt_funcs->setup_pptable(smu) == -EREMOTEIO);
		CHECK(!pm.before && !pm.after && !pm.writes && !pm.invalidations && !pm.fresh);
		CHECK(!t->power_play_table && !t->power_play_table_size && pm_parsed(false));
		CHECK(!memcmp(&pm.combo, &pm.sentinels, sizeof(pm.combo)));
	}
	mutex_destroy(&smu->message_lock);
	t->driver_table.cpu_addr = NULL;
	t->power_play_table = NULL;
	t->power_play_table_size = 0;
	t->driver_pptable = parsed;
	t->combo_pptable = allocation;
	CHECK(!smu->ppt_funcs->fini_smc_tables(smu));
	CHECK(!t->driver_pptable && !t->combo_pptable && !unexpected);
	printf("CPU PMFW: linked %u-byte combo transfer, no device or firmware\n", PM_BYTES);
	return 0;
}
