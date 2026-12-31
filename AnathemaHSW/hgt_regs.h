// Registers and commands of the Haswell render engine that hgt uses. Names and values from Linux's i915 as OpenBSD carries it
// (openbsd/src f7752989, sys/dev/pci/drm/i915: gt/intel_engine_regs.h, gt/intel_gt_regs.h, gt/intel_gpu_commands.h,
// gt/intel_gtt.h, i915_reg.h), MIT licence, Copyright (c) 2003-2023 Intel Corporation and others: notice in hgt.cpp.
#pragma once
#include <stdint.h>
#ifndef HGT_GEN
#define HGT_GEN 7                      // 75: Haswell, 8: Broadwell. The same sources are built once for each
#endif
enum : uint32_t {
	// PP_DIR_BASE reads back what is loaded. Its read-only twin 0x2518 is Gen6's: always 0 on a real HD 4600 (i915_gpu_error.c reads it on Gen6 only)
	RCS = 0x2000, VCS = 0x12000, VECS = 0x1a000, BCS = 0x22000,
	PSMI_CTL = 0x50, RING_TAIL = 0x2030, RING_HEAD = 0x2034, RING_START = 0x2038, RING_CTL = 0x203c, RING_IPEIR = 0x2064,
	RING_IPEHR = 0x2068, RING_INSTDONE = 0x206c, INSTDONE_SPAWNER = 1 << 21, RING_ACTHD = 0x2074, RING_HWSTAM = 0x2098, RING_MI_MODE = 0x209c,
	RING_IMR = 0x20a8, RING_EIR = 0x20b0, RING_INSTPM = 0x20c0, RING_BBADDR = 0x2140, PP_DIR_DCLV = 0x2220,
#if HGT_GEN == 8
	PP_DIR_BASE = 0x2270,                   // the first of four directory pointers, 8 bytes each, high half at +4
	RENDER_HWS_PGA = 0x2080, RESET_CTL = 0x20d0, RESET_REQUEST = 1, RESET_READY = 2, PAT_LO = 0x40e0, PAT_HI = 0x40e4,
	INSTPM_FORCE_ORDERING = 1 << 7, HDC_CHICKEN0 = 0x7300, HDC_FENCE_DEST_SLM_DISABLE = 1 << 14, HDC_DONOT_FETCH_MEM_WHEN_MASKED = 1 << 11,
	HDC_FORCE_CONTEXT_SAVE_RESTORE_NON_COHERENT = 1 << 5, HDC_FORCE_NON_COHERENT = 1 << 4, STC_OPT_4x4_DISABLE = 1 << 6,
	NP_PMA_FIX_ENABLE = 1 << 11, NP_EARLY_Z_FAILS_DISABLE = 1 << 13,     // of CACHE_MODE_1: a client may set these two (genxml/gen80.xml)
	L3CNTLREG = 0x7034, FUSE2 = 0x9120, EU_DISABLE0 = 0x9134, EU_DISABLE1 = 0x9138,       // i915_reg.h of Linux v4.9:2034-2051
	ROW_CHICKEN = 0xe4f0, PARTIAL_INSTRUCTION_SHOOTDOWN_DISABLE = 1 << 8, STALL_DOP_GATING_DISABLE = 1 << 5,
	ROW_CHICKEN2 = 0xe4f4, DOP_CLOCK_GATING_DISABLE = 1, SAMPLER_POWER_BYPASS_DIS = 1 << 1,
#else
	PP_DIR_BASE = 0x2228, RENDER_HWS_PGA = 0x4080,
#endif
	GFX_MODE = 0x229c, RING_FAULT = 0x4094,
	HEAD_ADDR = 0x1ffffc, RING_VALID = 1, STOP_RING = 1 << 8, MODE_IDLE = 1 << 9, SYNC_FLUSH = 1 << 5, TLB_INVALIDATE = 1 << 9,
	PPGTT_ENABLE = 1 << 9, REPLAY_MODE = 1 << 11, TLB_INVALIDATE_EXPLICIT = 1 << 13, ASYNC_FLIP_PERF_DISABLE = 1 << 14,
	SLEEP_MSG_DISABLE = 1, PREDICATE_RESULT_2 = 0x2214, FF_THREAD_MODE = 0x20a0, FF_VS_REF_CNT_FFME = 1 << 15,
	ARB_MODE = 0x4030, ARB_MODE_SWIZZLE = 1 << 5, TILECTL = 0x101000, TILECTL_SWZCTL = 1, FENCE0 = 0x100000, FENCES = 32, FENCE_VALID = 1,
	HS_INVOCATION_COUNT = 0x2300, DS_INVOCATION_COUNT = 0x2308, GS_PRIMITIVES_COUNT = 0x2330, CL_INVOCATION_COUNT = 0x2338, IA_VERTICES_COUNT = 0x2310, VS_INVOCATION_COUNT = 0x2320, PS_INVOCATION_COUNT = 0x2348, PS_DEPTH_COUNT = 0x2350, CS_INVOCATION_COUNT = 0x2290,
	GAM_ECOCHK = 0x4090, ECOCHK_PPGTT_WB = 3 << 3, ECOCHK_ARB_PRIO_SOL = 1 << 6, CACHE_MODE_0 = 0x7000, GT_MODE = 0x7008,
	WIZ_HASHING_MASK = 5 << 7, WIZ_HASHING_16x4 = 1 << 9, HIZ_RAW_STALL_OPT_DISABLE = 1 << 2,
	SQ_CHICKEN_MBC = 0x9030, SQ_CHICKEN_MBC_SQINTMOB = 1 << 11, GDRST = 0x941c, GRDOM_RENDER = 1 << 1,
	RPNSWREQ = 0xa008, RP_DOWN_TIMEOUT = 0xa010, RP_INTERRUPT_LIMITS = 0xa014, RPSTAT1 = 0xa01c, RP_CONTROL = 0xa024, RP_UP_THRESHOLD = 0xa02c,
	RP_DOWN_THRESHOLD = 0xa030, RP_UP_EI = 0xa068, RP_DOWN_EI = 0xa06c, RP_IDLE_HYSTERSIS = 0xa070, RP_CONTROL_ON = 1 << 11 | 2 << 9 | 1 << 8 | 1 << 7 | 2 << 3 | 2,
	 FORCEWAKE_MT = 0xa188, FORCEWAKE_ACK = 0x130044, THREAD_STATUS = 0x13805c, L3SQCREG1 = 0xb010,
	L3CNTLREG2 = 0xb020, L3CNTLREG3 = 0xb024, SCRATCH1 = 0xb038, SCRATCH1_L3_ATOMICS_DISABLE = 1 << 27,
	HALF_SLICE_CHICKEN3 = 0xe184, SAMPLE_C_PERFORMANCE = 1 << 9, ROW_CHICKEN3 = 0xe49c, ROW3_L3_ATOMICS_DISABLE = 1 << 6,
	// how deep the engine may sleep (intel_rc6.c)
	RC_CONTROL = 0xa090, RC_HW_ENABLE = 1u << 31, RC_TO_MODE = 1 << 28, RC_EI_MODE = 1 << 27, RC6_ENABLE = 1 << 18, RC_STATE = 0xa094, RC1_WAKE_RATE = 0xa098, RC6_WAKE_RATE = 0xa09c, RC6PP_WAKE_RATE = 0xa0a0,
	RC_INTERVAL = 0xa0a8, RC_IDLE_HYSTERESIS = 0xa0ac, RC_SLEEP = 0xa0b0, RC1E_THRESHOLD = 0xa0b4, RC6_THRESHOLD = 0xa0b8, RC6P_THRESHOLD = 0xa0bc, RC6PP_THRESHOLD = 0xa0c0,
	RING_MAX_IDLE = 0x2054, RC6_TIME = 0x138108,        // RC6_TIME: in 1.28 us, readable while it sleeps
	GT_DOMAIN_END = 0x40000,              // registers below it sleep with the engine (i915: __gen6_reg_read_fw_domains)
	LCPLL_CTL = 0x130040, LCPLL_OFF = 1u << 31, LCPLL_LOCK = 1 << 30,
	CACHE_MODE_1 = 0x7004, PIXEL_SUBSPAN_COLLECT_OPT_DISABLE = 1 << 6,
	GAC_ECO_BITS = 0x14090, ECOBITS_PPGTT_CACHE64B = 3 << 8, GTIMR = 0x44014, GTIIR = 0x44018, GTIER = 0x4401c, PMIIR = 0x44028,
	GT_RENDER_USER = 1, RP_STATE_CAP = 0x145998, GFX_FLSH_CNTL = 0x101008,
#if HGT_GEN == 8
	GSM = 0x800000, GT0_IIR = 0x44308,
#else
	GSM = 0x200000,
#endif
};
static inline uint32_t mEn(uint32_t b) { return b << 16 | b; }          // registers whose upper half says which bits to change
static inline uint32_t mDis(uint32_t b) { return b << 16; }
static inline uint32_t MI(uint32_t op, uint32_t flags) { return op << 23 | flags; }
enum : uint32_t {
	MI_GLOBAL_GTT = 1 << 22, MI_RESTORE_INHIBIT = 1, MI_RESTORE_EXT = 1 << 2, MI_SAVE_EXT = 1 << 3, MI_MM_SPACE_GTT = 1 << 8,
	MI_BATCH_PPGTT = 1 << 8, MI_BATCH_NON_SECURE = 1 << 13,
	OP_NOOP = 0, OP_USER_INTERRUPT = 2, OP_ARB_ON_OFF = 8, OP_BATCH_END = 0xa, OP_SET_CONTEXT = 0x18, OP_STORE_DW = 0x20,
	OP_LRI = 0x22, OP_SRM = 0x24, OP_LRM = 0x29, OP_BATCH_START = 0x31,
#if HGT_GEN == 8
	PIPE_CONTROL = 3u << 29 | 3 << 27 | 2 << 24 | 4,                      // six dwords
#else
	PIPE_CONTROL = 3u << 29 | 3 << 27 | 2 << 24 | 2,                      // four dwords
#endif
	PC_DEPTH_FLUSH = 1, PC_SCOREBOARD = 1 << 1, PC_STATE_INV = 1 << 2, PC_CONST_INV = 1 << 3, PC_VF_INV = 1 << 4,
	PC_DC_FLUSH = 1 << 5, PC_FLUSH_ENABLE = 1 << 7, PC_TEX_INV = 1 << 10, PC_INSN_INV = 1 << 11, PC_RT_FLUSH = 1 << 12,
	PC_QW_WRITE = 1 << 14, PC_MEDIA_CLEAR = 1 << 16, PC_TLB_INV = 1 << 18, PC_CS_STALL = 1 << 20, PC_GLOBAL_GTT = 1 << 24,
};
// One word into memory; a is a client's address, with MI_GLOBAL_GTT in flags the driver's. The one place that knows the order: Haswell wants the address last, and Broadwell given that order writes to address 0
static inline uint32_t *putStore(uint32_t *p, uint32_t flags, uint32_t a, uint32_t v)
{
	*p++ = MI(OP_STORE_DW, 2) | flags; *p++ = HGT_GEN == 8 ? a : 0; *p++ = HGT_GEN == 8 ? 0 : a; *p++ = v;
	return p;
}
enum : uint32_t {                                                         // for the execution units (hgt_eu.cpp)
	STATE_BASE_ADDRESS = 0x61010000, PIPELINE_SELECT = 0x69040000, MEDIA_VFE_STATE = 0x70000000, MEDIA_CURBE_LOAD = 0x70010000,
	MEDIA_INTERFACE_DESCRIPTOR_LOAD = 0x70020000, MEDIA_STATE_FLUSH = 0x70040000, MEDIA_OBJECT = 0x71000000, GPGPU_WALKER = 0x71050000,
	// How the level 3 cache is shared out: 16 ways each for local memory, URB, read-only data and data. The same for everybody,
	// as clients can't change it (values: Mesa's intel_l3_config.c and genxml/gen75.xml, MIT)
	L3SQCREG1_VALUE = 0xc << 19 | 4 << 14, L3CNTLREG2_VALUE = 1 | 16 << 1 | 1 << 7 | 16 << 14 | 16 << 21, L3CNTLREG3_VALUE = 0,
	// Broadwell: 24 ways for local memory, 16 URB, 16 data, 32 read-only. One of the splits in the manual (vol 7, "SLM Mode Allocation", row 2; ways of 8 KB there, 16 KB on GT3),
	// fields: genxml/gen80.xml. The register is part of each client's image (vol 7, its table of the image)
	L3CNTLREG_VALUE = 1 | 16 << 1 | 32 << 11 | 16 << 18,
};
#if HGT_GEN == 8
// Linux v4.9 i915_gem_gtt.c (gen8_pte_encode, gen8_pde_encode, bdw_setup_private_ppat), MIT. What a client maps has caching index 4 (write-back), directories 0; the global table always uses index 0
typedef uint64_t HgtPte;
enum : uint64_t { PTE_PRESENT = 1, PTE_WRITE = 2, PTE_CACHED = 1 << 7, PTE_ADDR = 0x7ffffff000ull, PAT_VALUE = 0x3b2b1b0b000a0907ull };
static inline uint64_t pteOf(uint64_t a) { return a | PTE_CACHED | PTE_WRITE | PTE_PRESENT; }
static inline uint64_t pteRO(uint64_t a) { return a | PTE_CACHED | PTE_PRESENT; }       // Gen8 keeps clients from writing there
static inline uint64_t pdeOf(uint64_t a) { return a | PTE_WRITE | PTE_PRESENT; }
#else
static inline uint32_t hswPTE(uint64_t a) { return (uint32_t)a | (uint32_t)((a >> 28) & 0x7f0) | 2 << 1 | 1; }  // write-back, LLC
static inline uint32_t hswPDE(uint64_t a) { return (uint32_t)a | (uint32_t)((a >> 28) & 0xff0) | 1; }
typedef uint32_t HgtPte;
static inline uint32_t pteOf(uint64_t a) { return hswPTE(a); }
static inline uint32_t pdeOf(uint64_t a) { return hswPDE(a); }
#endif
