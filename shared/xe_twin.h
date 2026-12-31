// Between AnathemaXe (the display server's call AGPU_SURFACE_TWIN) and AnathemaFB. SPDX-License-Identifier: MIT
// callPlatformFunction("AnathemaFBSurfaceTwin", false, op, AnaIntelTwinReq *): op 0 ask, 1 set, 2 clear; state: AGPU_TWIN_SHOWN | AGPU_TWIN_IS_SET.
// callPlatformFunction("AnathemaFBSurfaceTwinDrop", false, md): this memory is given back, what the display shows of it stays until the next
// frame. md null: the display server that set the twins is gone, and all of them with it.
#pragma once
struct AnaIntelTwinReq {
	uint32_t sid, stride;           // the surface; bytes a row
	uint64_t off, size;             // in md
	IOMemoryDescriptor *md;         // op 1 only: AnathemaFB retains it
	uint32_t state;                 // out
};
