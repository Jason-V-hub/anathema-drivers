/* SPDX-License-Identifier: MIT */
/* Discovery executable only. No register access is forwarded. The synthetic
 * GC discovery record's second base is deliberately not a device address. */
enum {
	M_CTL=0x1c, M_SEM=0x22, M_WATCH=0x2e, M_UTC=0x3c, M_PAGE=0x3f,
	M_RB=0x80, M_BASE=0x81, M_BASEH=0x82, M_RP=0x83, M_RPH=0x84,
	M_WP=0x85, M_WPH=0x86, M_RPAH=0x88, M_RPA=0x89, M_IB=0x8a,
	M_DB=0x92, M_DBO=0xab, M_WPAH=0xb2, M_WPA=0xb3, M_MINOR=0xb5,
	M_F32=0xb6 /* local array slot for the separate GC segment */
};
static struct {
	bool active, stopping;
	unsigned count, range, bells, completed, rejected;
	unsigned disabled, halted;
	u32 delayed, pending;
	u32 value[2][M_F32+1], reads[2][M_F32+1], writes[2][M_F32+1];
} sim;

/* The transaction needs to be coherent when the ring is enabled. Later
 * readback at the doorbell is too late to detect an ordering error. */
static bool
model_configured(unsigned i)
{
	const struct amdgpu_ring *r = gpu.rings[i];
	const u32 *v=sim.value[i], *w=sim.writes[i];
	return r && sim.range==1 && !v[M_MINOR] && !v[M_F32] && w[M_F32]==2 &&
	    w[M_MINOR]==2 && w[M_DB] && w[M_DBO] && !(r->gpu_addr & 255) &&
	    w[M_BASE] && w[M_BASEH] && w[M_RPA] && w[M_RPAH] && w[M_WPA] && w[M_WPAH] &&
	    v[M_BASEH] && v[M_RPAH] && v[M_WPAH] &&
	    (((u64)v[M_BASEH]<<32)|v[M_BASE])==(r->gpu_addr>>8) &&
	    (((u64)v[M_RPAH]<<32)|v[M_RPA])==r->rptr_gpu_addr &&
	    (((u64)v[M_WPAH]<<32)|v[M_WPA])==r->wptr_gpu_addr &&
	    v[M_DB]==0x10000000 && v[M_DBO]==(24+4*i)*4 &&
	    w[M_RP]==1 && w[M_RPH]==1 && w[M_WP]==2 && w[M_WPH]==2 &&
	    !v[M_RP] && !v[M_RPH] && !v[M_WP] && !v[M_WPH];
}

static u32
model_io(struct amdgpu_device *adev, u32 reg, u32 flags, bool write, u32 data)
{
	unsigned engine, key;
	if (adev != &gpu || flags || !sim.active || sim.count++ >= 128) goto bad;
	for (engine=0; engine<2; ++engine) {
		if (reg==0x1001+0x589a+0x20*engine) { key=M_F32; break; }
		key = reg-(0x1260+0x600*engine);
		if (key<=M_MINOR) break;
	}
	if (engine>=2) goto bad;
	switch (key) {
	case M_CTL: case M_F32: break;
	case M_RB: case M_IB: case M_DB: case M_DBO: case M_WATCH: case M_UTC: case M_PAGE:
		if (!sim.stopping && sim.bells!=engine) goto bad;
		break;
	case M_SEM: case M_BASE: case M_BASEH: case M_RP: case M_RPH: case M_WP: case M_WPH:
	case M_RPAH: case M_RPA: case M_WPAH: case M_WPA: case M_MINOR:
		if (sim.stopping || !write || sim.bells!=engine) goto bad;
		break;
	default: goto bad;
	}
	if (write) {
		u32 *m=sim.value[engine];
		/* The linked fini path disables both queues on both engines
		 * before halting either engine, including after a partial start. */
		if (sim.stopping) {
			if (key==M_RB || key==M_IB) {
				unsigned flag=1u<<(2*engine+(key==M_IB));
				if ((data&1) || (sim.disabled&flag) || sim.halted) goto bad;
				sim.disabled|=flag;
			} else if (key==M_F32) {
				if (data!=1 || sim.disabled!=15 || (sim.halted&(1u<<engine))) goto bad;
				sim.halted|=1u<<engine;
			} else if (key!=M_CTL || data || sim.disabled || sim.halted) goto bad;
		}
		if ((key==M_F32 && (data & 0x2000)) ||
		    (key==M_RB && (data&1) && (m[M_F32]&1 || m[M_MINOR] || !sim.range)) ||
		    (key==M_IB && (data&1) && !(m[M_RB]&1))) goto bad;
		if (!sim.stopping && engine==1 && key==sim.delayed) {
			if (!data || sim.pending) goto bad;
			sim.pending=data;
			return 0;
		}
		if (key==M_RB && (data&1)) {
			if (!model_configured(engine)) sim.rejected |= 1u<<engine;
			/* A delayed write is visible by the time the self-test runs.
			 * Keep the refusal even though its final readback will match. */
			if (engine==1 && sim.pending) {
				m[sim.delayed]=sim.pending;
				sim.writes[engine][sim.delayed]++;
				sim.pending=0;
			}
		}
		sim.writes[engine][key]++;
		m[key]=data;
	} else sim.reads[engine][key]++;
	return sim.value[engine][key];
bad:
	printf("CPU model refused %s reg=%#x value=%#x flags=%#x event=%u\n",
	    write ? "write" : "read",reg,data,flags,sim.count);
	unexpected++;
	return 0;
}
