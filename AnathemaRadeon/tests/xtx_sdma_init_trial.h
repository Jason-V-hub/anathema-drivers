/* SPDX-License-Identifier: MIT */
/* No VF, no real NBIO, no device pointer, no actual firmware start. */
static void
trial_range(struct amdgpu_device *adev, int instance, bool enable, int first, int count)
{
	if (!sim.active || sim.stopping || adev!=&gpu || instance || !enable ||
	    first!=24 || count!=8 || sim.range || sim.bells || sim.value[0][M_MINOR]!=1) unexpected++;
	else sim.range++;
}

static int
trial_init_bell(struct amdgpu_device *adev, u32 index, u64 bytes)
{
	unsigned i=sim.bells;
	CHECK(sim.active && !sim.stopping && !unexpected && i<2 && sim.range==1);
	struct amdgpu_ring *r=gpu.rings[i];
	const u32 *v=sim.value[i], *w=sim.writes[i];
	CHECK(!r->sched.ready && (i==0 || gpu.rings[0]->sched.ready));
	CHECK(!v[M_F32] && v[M_CTL]==0x10000000 && v[M_RB]==0x801817 && v[M_IB]==1);
	CHECK(v[M_DB]==0x10000000 && v[M_DBO]==(24+4*i)*4 && !v[M_MINOR]);
	CHECK(v[M_WATCH]==1 && v[M_UTC]==0x609 && (v[M_PAGE]&0x1000000));
	CHECK(!v[M_RP] && !v[M_RPH] && !v[M_WP] && !v[M_WPH] && !v[M_SEM]);
	CHECK(w[M_F32]==2 && w[M_MINOR]==2 && w[M_RB]==2 && w[M_IB]==1);
	CHECK(w[M_WP]==2 && w[M_WPH]==2 && w[M_RP]==1 && w[M_RPH]==1);
	CHECK(w[M_RPA] && w[M_RPAH] && w[M_WPA] && w[M_WPAH] && w[M_BASE] && w[M_BASEH]);
	CHECK((((u64)v[M_BASEH]<<32)|v[M_BASE])==(r->gpu_addr>>8));
	CHECK((((u64)v[M_RPAH]<<32)|v[M_RPA])==r->rptr_gpu_addr);
	CHECK((((u64)v[M_WPAH]<<32)|v[M_WPA])==r->wptr_gpu_addr);

	CHECK(model_configured(i));
	if (sim.rejected) {
		CHECK(i==1 && sim.rejected==2 && sim.delayed && !sim.pending);
		CHECK(index==28 && bytes==64 && r->wptr==16);
		++sim.bells;
		return 0; /* No modeled fetch or completion following an early enable. */
	}
	bell.ring=r;
	bell.origin=0;
	bell.complete=!((i==0 && discovery_model==STALL0) || (i==1 && discovery_model==STALL1));
	bell.calls=bell.writes=0;
	shadow_ptr(bell.expected,r->wptr_offs,16);
	bell.expected[bell.slot]=0xcafedead;
	int bad=capture_test_write(adev,index,bytes);
	bell.ring=NULL;
	CHECK(!bad && bell.calls==1 && bell.writes==bell.complete);
	sim.bells++;
	if (bell.complete) {
		sim.completed++;
		bell.expected[bell.slot]=0xdeadbeef;
		shadow_ptr(bell.expected,r->rptr_offs,16);
	}
	CHECK(!memcmp(writeback,bell.expected,sizeof(writeback)));
	return 0;
}

static int
test_linked_start(struct amdgpu_ip_block *copy)
{
	static const struct amdgpu_nbio_funcs nbio = { .sdma_doorbell_range=trial_range };
	const struct amdgpu_nbio_funcs *saved=gpu.nbio.funcs;
	unsigned timeout=gpu.usec_timeout, range=gpu.doorbell_index.sdma_doorbell_range;
	unsigned long used[ARRAY_SIZE(gpu.wb.used)];
	CHECK(discovery_model>=STALL0 && discovery_model<=LATE_ROUTE && gpu.firmware.load_type==AMDGPU_FW_LOAD_PSP);
	CHECK(!gpu.rmmio && !amdgpu_sriov_vf(&gpu) && !copy->status.hw && !unexpected);
	CHECK(!sim.active && !capture_copy && !bell.ring);
	CHECK(copy->version->funcs->hw_init && copy->version->funcs->hw_fini);
	CHECK(gpu.reg_offset[GC_HWIP][0][1]==0x1001);
	CHECK(!gpu.rings[0]->sched.ready && !gpu.rings[1]->sched.ready);
	for (unsigned i=0; i<2; ++i) {
		const struct amdgpu_ring *r=gpu.rings[i];
		u32 rp=r->rptr_offs, wp=r->wptr_offs;
		CHECK(r->me==i && !r->is_mes_queue && r->use_doorbell && r->funcs->test_ring);
		CHECK(r->funcs->align_mask==15 && r->funcs->support_64bit_ptrs && r->buf_mask==2047);
		CHECK(rp<ARRAY_SIZE(writeback)-1 && wp<ARRAY_SIZE(writeback)-1 && !((rp|wp)&7));
		CHECK(r->rptr_cpu_addr==&writeback[rp] && r->wptr_cpu_addr==&writeback[wp]);
	}
	memcpy(used,gpu.wb.used,sizeof(used));
	CHECK(!amdgpu_device_wb_get(&gpu,&bell.slot) && bell.slot<ARRAY_SIZE(writeback));
	memcpy(bell.leased,gpu.wb.used,sizeof(bell.leased));
	amdgpu_device_wb_free(&gpu,bell.slot);
	CHECK(!(bell.slot&7) && memcmp(used,bell.leased,sizeof(used)) && !memcmp(used,gpu.wb.used,sizeof(used)));
	memcpy(bell.expected,writeback,sizeof(writeback));
	memset(&sim,0,sizeof(sim));
	sim.value[0][M_F32]=sim.value[1][M_F32]=1;
	switch (discovery_model) {
	case LATE_BASE: sim.delayed=M_BASEH; break;
	case LATE_RPTR: sim.delayed=M_RPAH; break;
	case LATE_WPTR: sim.delayed=M_WPAH; break;
	case LATE_ROUTE: sim.delayed=M_DBO; break;
	default: break;
	}
	gpu.nbio.funcs=&nbio;
	gpu.usec_timeout=3;
	gpu.doorbell_index.sdma_doorbell_range=4;
	sim.active=true;
	capture_copy=trial_init_bell;
	int rc=copy->version->funcs->hw_init(copy);
	capture_copy=NULL;
	unsigned first=gpu.rings[0]->sched.ready, second=gpu.rings[1]->sched.ready;
	unsigned accesses=sim.count;
	unsigned completed=0;
	int transfer=0;
	/* A partial start can leave one scheduler marked ready. Never accept it
	 * in isolation. This condition lives entirely inside the CPU model. */
	if (!rc && !unexpected && !sim.rejected && first && second && sim.completed==2 && sim.bells==2 &&
	    !memcmp(used,gpu.wb.used,sizeof(used))) {
		for (unsigned i=0; i<2; ++i) {
			transfer=test_copy_publication(gpu.rings[i]);
			if (transfer) break;
			++completed;
		}
	}
	bool untouched=!sim.writes[1][M_RB] && !sim.writes[1][M_IB];
	sim.stopping=true;
	int fini=copy->version->funcs->hw_fini(copy);
	sim.active=false;
	gpu.nbio.funcs=saved;
	gpu.usec_timeout=timeout;
	gpu.doorbell_index.sdma_doorbell_range=range;
	printf("CPU only: hw_init fixture %u, rc=%d, %u register events, %u doorbells, ready=%u/%u, copies=%u, rejected=%x, fini=%d, unexpected=%u\n",
	    discovery_model,rc,accesses,sim.bells,first,second,completed,sim.rejected,fini,unexpected);
	CHECK(sim.rejected==(discovery_model>=LATE_BASE ? 2u : 0u));
	CHECK(!unexpected && !fini && !copy->status.hw && sim.range==1);
	CHECK(sim.disabled==15 && sim.halted==3 && !sim.pending);
	CHECK(!transfer && completed==(discovery_model==START_BOTH ? 2 : 0));
	CHECK(accesses==(discovery_model==STALL0 ? 40 : 72) && sim.count==accesses+16);
	CHECK(rc==(discovery_model==START_BOTH ? 0 : -ETIMEDOUT));
	CHECK(sim.bells==(discovery_model==STALL0 ? 1 : 2) && sim.completed==first+second);
	CHECK(first==(discovery_model!=STALL0) && second==(discovery_model==START_BOTH));
	CHECK(untouched==(discovery_model==STALL0) && !memcmp(used,gpu.wb.used,sizeof(used)));
	for (unsigned i=0;i<2;++i) {
		u32 *v=sim.value[i];
		CHECK(v[M_F32]==1 && !v[M_CTL] && !(v[M_RB]&1) && !(v[M_IB]&1));
		/* The test helper marks the mock ready without starting a scheduler. */
		gpu.rings[i]->sched.ready=false;
	}
	return 0;
}
