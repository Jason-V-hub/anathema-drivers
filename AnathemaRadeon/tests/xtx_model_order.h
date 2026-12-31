/* SPDX-License-Identifier: MIT */
/* Synthetic register numbers understood only by model_io. */
static void
order_write(unsigned engine, u32 key, u32 data)
{
	u32 reg = key == M_F32 ? 0x1001 + 0x589a + 0x20 * engine :
	    0x1260 + 0x600 * engine + key;

	model_io(&gpu, reg, 0, true, data);
}

int
discovery_model_order(void)
{
	static struct amdgpu_ring ring = {
		.gpu_addr = 0x123456789a00ULL,
		.rptr_gpu_addr = 0x23456789ab00ULL,
		.wptr_gpu_addr = 0x3456789abc00ULL,
	};
	const u32 base_hi = ring.gpu_addr >> 40;
	const u32 wptr_hi = ring.wptr_gpu_addr >> 32;
	u32 *v = sim.value[0], *w = sim.writes[0];

	/* Seed completed zero-valued control and pointer writes. */
	memset(&sim, 0, sizeof(sim));
	sim.active = true;
	sim.range = 1;
	gpu.rings[0] = &ring;
	w[M_F32] = w[M_MINOR] = w[M_WP] = w[M_WPH] = 2;
	w[M_RP] = w[M_RPH] = 1;
	order_write(0, M_DB, 0x10000000);
	order_write(0, M_DBO, 24 * 4);
	order_write(0, M_BASE, (u32)(ring.gpu_addr >> 8));
	order_write(0, M_BASEH, base_hi);
	order_write(0, M_RPA, (u32)ring.rptr_gpu_addr);
	order_write(0, M_RPAH, ring.rptr_gpu_addr >> 32);
	order_write(0, M_WPA, (u32)ring.wptr_gpu_addr);
	order_write(0, M_WPAH, wptr_hi);
	CHECK(!unexpected && model_configured(0));

	/* Reconstructing a byte address would discard BASE_HI bit 31. */
	order_write(0, M_BASEH, base_hi | 0x80000000u);
	CHECK(((((u64)v[M_BASEH] << 32) | v[M_BASE]) << 8) == ring.gpu_addr);
	CHECK(!model_configured(0));
	order_write(0, M_BASEH, base_hi);
	CHECK(model_configured(0));
	order_write(0, M_RB, 1);
	CHECK(v[M_RB] == 1 && !sim.rejected && !unexpected);

	/* The correct high word arrives after enable but before any bell. */
	order_write(0, M_RB, 0);
	order_write(0, M_WPAH, wptr_hi ^ 1u);
	CHECK(!v[M_RB] && v[M_WPAH] && !model_configured(0) && !sim.rejected);
	order_write(0, M_RB, 1);
	CHECK(v[M_RB] == 1 && sim.rejected == 1 && !unexpected);
	order_write(0, M_WPAH, wptr_hi);
	CHECK(model_configured(0) && sim.rejected == 1 && !sim.bells && !unexpected);

	/* Even HALT 0 must wait for the last queue on engine 1. */
	sim.stopping = true;
	for (unsigned i = 0; i < 2; ++i)
		sim.value[i][M_RB] = sim.value[i][M_IB] = 1;
	order_write(0, M_RB, 0);
	order_write(0, M_IB, 0);
	order_write(1, M_RB, 0);
	CHECK(sim.disabled == 7 && !sim.halted && !unexpected);
	printf("Expecting one refused HALT before the final queue disable\n");
	order_write(0, M_F32, 1);
	CHECK(unexpected == 1 && sim.disabled == 7 && !sim.halted);
	CHECK(!v[M_F32] && w[M_F32] == 2);
	unexpected = 0;
	order_write(1, M_IB, 0);
	CHECK(sim.disabled == 15 && !sim.halted && !unexpected);
	for (unsigned i = 0; i < 2; ++i)
		CHECK(!sim.value[i][M_RB] && !sim.value[i][M_IB]);
	order_write(0, M_F32, 1);
	CHECK(sim.halted == 1 && v[M_F32] == 1 && !unexpected);
	order_write(1, M_F32, 1);
	CHECK(sim.halted == 3 && sim.value[1][M_F32] == 1 && !unexpected);
	sim.active = false;
	return 0;
}
