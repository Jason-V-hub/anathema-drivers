/* SPDX-License-Identifier: MIT */
/* CPU-only PSP hw_init observation. No unhandled access is forwarded.
 * Each script stops by the first TMR allocation request.
 * A scripted reply never represents firmware execution or acceptance. */
#include "amdgpu.h"
#include "amdgpu_reset.h"
#include "psp_v13_0.h"

int xkpi_init(int);
#define CHECK(c) do { if (!(c)) { printf("PSP fixture failed at %d: %s\n", __LINE__, #c); return 1; } } while (0)
enum psp_boot_test { CHAIN_KDB, CHAIN_SPL, CHAIN_SYS, CHAIN_SOS, CHAIN_PRE, CHAIN_KM, CHAIN_ALLOC,
                     CHAIN_TOC, CHAIN_TMR, CHAIN_STATUS };
static enum psp_boot_test fault_case;
static struct amdgpu_device gpu;
static struct device dev;
enum { CMD_BYTES = 4096, GUARD_BYTES = 16 };
static u8 psp_staging[PSP_1_MEG + GUARD_BYTES] __attribute__((aligned(4096)));
static u8 psp_fence[PSP_FENCE_BUFFER_SIZE + GUARD_BYTES] __attribute__((aligned(4096)));
static struct psp_gfx_cmd_resp request;
static union {
	struct psp_gfx_cmd_resp msg;
	u8 bytes[CMD_BYTES + GUARD_BYTES];
} psp_cmd __attribute__((aligned(4096)));
/* Distinctive synthetic bytes only. No PSP binaries, descriptors or
 * other payloads are read from a file or sent to a device. */
static u8 kdb[64], spl[32], sysdrv[256], sos[128], toc[48];

enum { PATH_ARG = 0x3064, PATH_CMD = 0x3063, PATH_LIFE = 0x3091,
       PATH_VERSION = 0x307a, PATH_RING = 0x3080, PATH_WPTR = 0x3083 };
enum { PATH_READ, PATH_WRITE, PATH_FLUSH, PATH_INVALIDATE, PATH_REFUSE };
enum { CMD_MC = 0x6a003000, FENCE_MC = 0x6b007000, TMR_BYTES = 0x5000 };
_Static_assert(sizeof(struct psp_gfx_rb_frame) == 64, "KM frame");
_Static_assert(sizeof(struct psp_gfx_cmd_resp) == 1024, "KM command");
_Static_assert(GFX_CMD_ID_LOAD_TOC == 0x20, "LOAD_TOC command");
static const u64 path_km_address = 0x1283579000ULL;
struct psp_path_event { u32 reg, value; unsigned op, component; };
static struct {
	struct psp_path_event steps[64];
	unsigned count, used, alloc, freed, empty, issued;
	bool active, spl_kdb;
	struct amdgpu_bo bo;
	u8 ring[4096] __attribute__((aligned(4096)));
	u8 ring_guard[GUARD_BYTES];
} path;

static void path_error(const char *why, u32 reg, u32 data)
{
	printf("CPU PSP path unexpected %s at %u/%u: reg=%#x value=%#x\n", why, path.used, path.count, reg, data);
	__builtin_abort();
}

static void path_step(u32 reg, u32 value, unsigned op, unsigned component)
{
	if (path.count >= ARRAY_SIZE(path.steps)) path_error("step overflow", reg, value);
	path.steps[path.count++] = (struct psp_path_event){reg, value, op, component};
}

static void path_plan(enum psp_boot_test fault)
{
	const u32 ready_word = 0x80000000;
	const u32 commands[] = {0x80000, 0x10000000, 0x10000, 0x20000};
	/* The linked error path requests ring destruction even after a
	 * failed allocation. Record it without granting ownership. */
	if (fault == CHAIN_ALLOC) goto stop;
	for (unsigned i = 0; i < 4; ++i) {
		path_step(PATH_LIFE, 0, 0, 0);
		path_step(PATH_CMD, ready_word, 0, 0);
		path_step(PATH_ARG, 0x800, 1, i+1);
		path_step(PATH_CMD, commands[i], 1, i+1);
		if (i < 3) {
			if (fault == CHAIN_KDB + i) {
				/* Error bits must not pass the exact-ready check. */
				for (unsigned k = 0; k < 20; ++k) path_step(PATH_CMD, ready_word | 1, 0, 0);
				goto stop;
			}
			path_step(PATH_CMD, commands[i], 0, 0);
			path_step(PATH_CMD, ready_word, 0, 0);
		} else {
			/* Initial read, unchanged observation, then optional advance. */
			path_step(PATH_LIFE, 0x42, 0, 0);
			path_step(PATH_LIFE, 0x42, 0, 0);
			path_step(PATH_LIFE, fault == CHAIN_SOS ? 0x42 : 0x43, 0, 0);
			if (fault == CHAIN_SOS) goto stop;
			path_step(PATH_VERSION, 0x11223344, 0, 0);
		}
	}
	if (fault == CHAIN_PRE) {
		path_step(PATH_RING, 0, 0, 0);
		path_step(PATH_RING, 0, 0, 0);
		goto stop;
	}
	path_step(PATH_RING, ready_word, 0, 0);
	path_step(0x3085, 0x83579000, 1, 0);
	path_step(0x3086, 0x12, 1, 0);
	path_step(0x3087, 4096, 1, 0);
	path_step(PATH_RING, 0x20000, 1, 0);
	if (fault >= CHAIN_TOC) {
		path_step(PATH_RING, ready_word, PATH_READ, 0);
		path_step(PATH_WPTR, 0, PATH_READ, 0);
		path_step(0, 0, PATH_FLUSH, 0);
		path_step(PATH_WPTR, 16, PATH_WRITE, 0);
		path_step(0, 0, PATH_INVALIDATE, 0);
		path_step(0, 0, fault == CHAIN_TOC ? PATH_INVALIDATE : PATH_REFUSE, 0);
	} else {
		path_step(PATH_RING, ready_word | 1, 0, 0);
		path_step(PATH_RING, ready_word | 1, 0, 0);
	}
stop:
	path_step(PATH_RING, 0x30000, 1, 0);
	path_step(PATH_RING, ready_word, 0, 0);
}

/* Compare against the original fixture, independently of the descriptors
 * handed to the linked driver. In this revision command 2 stages KDB
 * again. Record the observation without treating it as a hardware rule. */
static bool staged(unsigned component)
{
	static const unsigned sizes[] = {0, 64, 64, 256, 128, 48};
	static const unsigned seeds[] = {0, 0x57, 0x57, 0x61, 0x97, 0xcd};
	if (!component || component >= ARRAY_SIZE(sizes)) return false;
	for (unsigned n = 0; n < PSP_1_MEG; ++n) {
		u8 expected = n < sizes[component] ? (u8)(n * 13 + seeds[component]) : 0;
		if (psp_staging[n] != expected) return false;
	}
	return true;
}

static void path_bytes(const u8 *buf, size_t first, size_t end, u8 expected)
{
	for (size_t i = first; i < end; ++i)
		if (buf[i] != expected) path_error("buffer byte", i, buf[i]);
}

static void path_fence(int submitted, u32 completed)
{
	if (atomic_read(&gpu.psp.fence_value) != submitted || memcmp(psp_fence, &completed, sizeof completed))
		path_error("fence", submitted, completed);
	path_bytes(psp_fence, sizeof completed, PSP_FENCE_BUFFER_SIZE, 0);
}

/* Check the full request at flush and publication, then the copied reply. */
static void path_toc(bool reply)
{
	const struct psp_context *p = &gpu.psp;
	const struct psp_gfx_rb_frame frame = {
		.cmd_buf_addr_lo = CMD_MC, .fence_addr_lo = FENCE_MC, .fence_value = 1
	};
	struct psp_gfx_cmd_resp cmd = {0};
	cmd.cmd_id = GFX_CMD_ID_LOAD_TOC;
	cmd.cmd.cmd_load_toc.toc_phy_addr_lo = 0x80000000;
	cmd.cmd.cmd_load_toc.toc_size = sizeof toc;
	if (reply) {
		cmd.resp.status = fault_case == CHAIN_STATUS;
		cmd.resp.tmr_size = TMR_BYTES;
	}
	if (p->toc.start_addr != toc || p->toc.size_bytes != sizeof toc || !staged(5) ||
	    p->cmd != &request || p->cmd_buf_mem != &psp_cmd.msg || p->fence_buf != (void *)psp_fence ||
	    p->tmr_bo || p->tmr_mc_addr || memcmp(path.ring, &frame, sizeof frame) ||
	    memcmp(&request, &cmd, sizeof cmd) || memcmp(&psp_cmd.msg, &cmd, sizeof cmd))
		path_error("LOAD_TOC", request.cmd_id, request.resp.status);
	path_bytes(path.ring, sizeof frame, sizeof path.ring, 0);
	path_bytes(psp_cmd.bytes, sizeof cmd, CMD_BYTES, 0);
	path_fence(1, reply);
}

static void path_publish(void)
{
	const u32 done = 1;
	path_toc(false);
	if (fault_case == CHAIN_TOC) return;
	psp_cmd.msg.resp.status = fault_case == CHAIN_STATUS;
	psp_cmd.msg.resp.tmr_size = TMR_BYTES;
	memcpy(psp_fence, &done, sizeof done);
}

/* One ordered script covers MMIO, HDP callbacks and the allocation refusal. */
static u32 path_event(struct amdgpu_device *adev, u32 reg, u32 value, u32 flags, unsigned op)
{
	const struct psp_path_event *e = &path.steps[path.used];
	if (!path.active || adev != &gpu || flags || path.used >= path.count || path.alloc != 1 || path.freed ||
	    e->reg != reg || e->op != op || (op == PATH_WRITE && e->value != value)) path_error("event", reg, value);
	if (reg == PATH_WPTR && op == PATH_WRITE) path_publish();
	if (e->component) {
		if (!staged(e->component)) path_error("payload or stale tail", reg, value);
		if (e->component == 2) path.spl_kdb = true;
		if (reg == PATH_CMD) ++path.issued;
	}
	++path.used;
	return e->value;
}

u32 __wrap_amdgpu_device_rreg(struct amdgpu_device *adev, u32 reg, u32 flags)
{
	return path_event(adev, reg, 0, flags, PATH_READ);
}

void __wrap_amdgpu_device_wreg(struct amdgpu_device *adev, u32 reg, u32 value, u32 flags)
{
	path_event(adev, reg, value, flags, PATH_WRITE);
}

static void path_flush(struct amdgpu_device *adev, struct amdgpu_ring *ring)
{
	if (ring) path_error("HDP flush ring", 0, 0);
	path_event(adev, 0, 0, 0, PATH_FLUSH);
	path_toc(false);
}

static void path_invalidate(struct amdgpu_device *adev, struct amdgpu_ring *ring)
{
	if (ring) path_error("HDP invalidate ring", 0, 0);
	path_event(adev, 0, 0, 0, PATH_INVALIDATE);
	path_fence(1, fault_case != CHAIN_TOC);
}

void __wrap_amdgpu_device_vram_access(struct amdgpu_device *adev, loff_t pos, void *data, size_t n, bool write)
{
	(void)adev; (void)pos; (void)data; (void)n; (void)write;
	path_error("unexpected VRAM", 0, 0);
}

static bool path_slots(struct amdgpu_bo **bo, u64 *va, void **ptr)
{
	struct psp_ring *km = &gpu.psp.km_ring;
	return bo == &gpu.firmware.rbuf && va == &km->ring_mem_mc_addr &&
	       ptr == (void **)&km->ring_mem && km->ring_type == 2;
}

int __wrap_amdgpu_bo_create_kernel(struct amdgpu_device *adev, unsigned long bytes, int align,
                                    u32 domain, struct amdgpu_bo **bo, u64 *va, void **ptr)
{
	if (bo == &gpu.psp.tmr_bo) {
		/* Both reply statuses reach this request. Never grant ownership. */
		path_event(adev, 0, 0, 0, PATH_REFUSE);
		if (va != &gpu.psp.tmr_mc_addr || *va || *bo || ptr || bytes != TMR_BYTES ||
		    align != PSP_1_MEG || domain != AMDGPU_GEM_DOMAIN_VRAM)
			path_error("TMR allocation", bytes, domain);
		path_toc(true);
		return -ENOMEM;
	}
	if (!path.active || adev != &gpu || bytes != sizeof(path.ring) || align != PAGE_SIZE ||
	    domain != (AMDGPU_GEM_DOMAIN_VRAM | AMDGPU_GEM_DOMAIN_GTT) ||
	    gpu.psp.km_ring.ring_size != 4096 || !path_slots(bo,va,ptr) || *bo || *va || *ptr || path.alloc++ || path.used)
		path_error("KM allocation", 0, 0);
	if (fault_case == CHAIN_ALLOC) return -ENOMEM;
	*bo = &path.bo;
	*va = path_km_address;
	*ptr = path.ring;
	return 0;
}

void __wrap_amdgpu_bo_free_kernel(struct amdgpu_bo **bo, u64 *va, void **ptr)
{
	if (!path.active) path_error("BO outside test", 0, 0);
	if (fault_case == CHAIN_ALLOC) {
		if (!path_slots(bo,va,ptr) || path.alloc != 1 || path.empty++ || path.used != path.count ||
		    gpu.psp.km_ring.ring_size || *bo || *va || *ptr) path_error("KM empty release", 0, 0);
		return;
	}
	if (gpu.psp.km_ring.ring_size != 4096 || !path_slots(bo,va,ptr) || path.alloc != 1 || path.freed++ || path.used != path.count ||
	    *bo != &path.bo || *va != path_km_address || *ptr != path.ring)
		path_error("KM release", 0, 0);
	*bo = NULL;
	*ptr = NULL;
	*va = 0;
}

static int psp_path_test(struct amdgpu_ip_block *block)
{
	static struct amdgpu_reset_domain domain;
	struct psp_context *psp = &gpu.psp;
	enum psp_boot_test fault = fault_case;
	bool submitted = fault >= CHAIN_TOC;
	CHECK(block->adev == &gpu && block->version->funcs->hw_init && !gpu.reset_domain);
	CHECK(gpu.asic_funcs && gpu.asic_funcs->flush_hdp == path_flush && gpu.asic_funcs->invalidate_hdp == path_invalidate);
	CHECK(gpu.firmware.load_type == AMDGPU_FW_LOAD_PSP && !gpu.firmware.rbuf);
	CHECK(!gpu.no_hw_access && !gpu.in_suspend && !psp->mem_train_ctx.enable_mem_training);
	CHECK(psp->fw_pri_buf == psp_staging && psp->fw_pri_mc_addr == 0x80000000ULL);
	CHECK(!psp->tmr_bo && !psp->tmr_mc_addr && !psp->boot_time_tmr && !atomic_read(&psp->fence_value));
	CHECK(!gpu.num_rings && !path.active);
	for (unsigned i = 0; i < AMDGPU_UCODE_ID_MAXIMUM; ++i) CHECK(!gpu.firmware.ucode[i].fw);
	memset(psp_cmd.bytes, 0x39, sizeof psp_cmd.bytes);
	memset(psp_staging, 0x87, sizeof(psp_staging));
	memset(psp_fence, 0x57, sizeof(psp_fence));
	memset(path.ring_guard, 0xab, sizeof path.ring_guard);
	gpu.reset_domain = &domain;
	mutex_init(&gpu.psp.mutex);
	mutex_init(&gpu.firmware.mutex);
	gpu.usec_timeout = 2;
	gpu.psp_timeout = 2;
	path_plan(fault);
	path.active = true;
	int rc = block->version->funcs->hw_init(block);
	path.active = false;
	mutex_destroy(&gpu.firmware.mutex);
	mutex_destroy(&gpu.psp.mutex);
	gpu.reset_domain = NULL;
	printf("CPU PSP path %u: hw_rc=%d events=%u/%u commands=%u SPL_staged_KDB=%u version=%#x KM_alloc=%u free=%u\n",
	    fault, rc, path.used, path.count, path.issued, path.spl_kdb, psp->sos.fw_version, path.alloc, path.freed);
	CHECK(rc == -EINVAL && path.used == path.count && path.alloc == 1);
	CHECK(path.empty == (fault == CHAIN_ALLOC));
	CHECK(path.freed == (fault != CHAIN_ALLOC) && !gpu.firmware.rbuf && !psp->km_ring.ring_mem);
	CHECK(!psp->km_ring.ring_mem_mc_addr && !gpu.num_rings && !block->status.hw);
	CHECK(path.issued == (fault == CHAIN_ALLOC ? 0 : fault <= CHAIN_SOS ? fault - CHAIN_KDB + 1 : 4));
	CHECK(path.spl_kdb == (path.issued >= 2));
	CHECK(psp->sos.fw_version == ((fault == CHAIN_PRE || fault == CHAIN_KM || submitted) ? 0x11223344u : 0x55667788u));
	CHECK(gpu.firmware.load_type == AMDGPU_FW_LOAD_DIRECT);
	CHECK(!psp->tmr_bo && !psp->tmr_mc_addr);
	path_bytes(psp_staging, PSP_1_MEG, sizeof psp_staging, 0x87);
	path_bytes(psp_fence, PSP_FENCE_BUFFER_SIZE, sizeof psp_fence, 0x57);
	path_bytes(psp_cmd.bytes, CMD_BYTES, sizeof psp_cmd.bytes, 0x39);
	path_bytes(path.ring_guard, 0, sizeof path.ring_guard, 0xab);
	if (submitted) {
		path_toc(fault != CHAIN_TOC);
	} else {
		path_fence(0, 0);
		path_bytes(psp_cmd.bytes, 0, CMD_BYTES, 0x39);
		path_bytes(path.ring, 0, sizeof path.ring, 0);
	}
	return 0;
}

static void descriptor(struct psp_bin_desc *b, u8 *data, unsigned bytes, u8 id)
{
	for (unsigned n = 0; n < bytes; ++n) data[n] = (u8)(n * 13 + id);
	b->size_bytes = bytes;
	b->start_addr = data;
	b->fw_version = 0x55667788;
}

int main(int argc, char **argv)
{
	static const char *const cases[] = { "kdb", "spl", "sys", "sos", "pre", "km", "alloc", "toc", "tmr", "status" };
	static const struct amdgpu_asic_funcs ops = {
		.flush_hdp = path_flush, .invalidate_hdp = path_invalidate
	};
	static u32 offsets[8] = {0x3000};
	struct psp_context *psp = &gpu.psp;
	struct amdgpu_ip_block *block = &gpu.ip_blocks[0];
	unsigned which = 0;
	if (argc != 2) return 2;
	while (which < ARRAY_SIZE(cases) && strcmp(argv[1], cases[which])) ++which;
	if (which == ARRAY_SIZE(cases)) return 2;
	fault_case = (enum psp_boot_test)which;
	CHECK(!xkpi_init(0));
	gpu.dev = &dev;
	gpu.asic_funcs = &ops;
	gpu.firmware.load_type = AMDGPU_FW_LOAD_PSP;
	gpu.reg_offset[MP0_HWIP][0] = offsets;
	gpu.ip_versions[MP0_HWIP][0] = IP_VERSION(13, 0, 0);
	block->adev = &gpu;
	block->version = &psp_v13_0_ip_block;
	psp->adev = &gpu;
	psp->fw_pri_buf = psp_staging;
	psp->fw_pri_mc_addr = 0x80000000ULL;
	/* A discrete GPU advertises VRAM. The TMR must be requested there,
	 * even when the preceding BOs could also use GTT. */
	gpu.gmc.real_vram_size = 64ULL << 20;
	psp->cmd = &request;
	psp->cmd_buf_mem = &psp_cmd.msg;
	psp->cmd_buf_mc_addr = CMD_MC;
	psp->fence_buf = psp_fence;
	psp->fence_buf_mc_addr = FENCE_MC;
	psp_v13_0_set_psp_funcs(psp);
	descriptor(&psp->kdb, kdb, sizeof(kdb), 0x57);
	descriptor(&psp->spl, spl, sizeof(spl), 0x1a);
	descriptor(&psp->sys, sysdrv, sizeof(sysdrv), 0x61);
	descriptor(&psp->sos, sos, sizeof(sos), 0x97);
	if (fault_case >= CHAIN_TOC) descriptor(&psp->toc, toc, sizeof(toc), 0xcd);
	/* Negative controls for the observer, before invoking the driver. */
	memcpy(psp_staging, spl, sizeof(spl));
	CHECK(!staged(2));
	memcpy(psp_staging, kdb, sizeof(kdb));
	CHECK(staged(1) && staged(2) && !staged(3));
	psp_staging[sizeof(kdb)] = 1;
	CHECK(!staged(1));
	memcpy(psp_staging, sysdrv, sizeof(sysdrv));
	CHECK(staged(3));
	psp_staging[sizeof(sysdrv)-1] ^= 1;
	CHECK(!staged(3));
	CHECK(!psp_path_test(block));
	printf("PSP 13.0.0 %s control passed on synthetic RAM\n", argv[1]);
	return 0;
}
