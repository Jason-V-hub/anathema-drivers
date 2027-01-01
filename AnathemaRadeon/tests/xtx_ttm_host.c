/* SPDX-License-Identifier: MIT */
/* Compile the pinned TTM unit with its usual flags in the userspace
 * comparison only. Never give the helper a real device or reserve a BO. */
#include "amdgpu_ttm.c"

void xtx_ttm_training(uint64_t bytes, uint32_t reserved,
                      uint64_t *c2p, uint64_t *p2c, uint64_t *count)
{
	static struct amdgpu_device sample;
	struct psp_memory_training_context *ctx = &sample.psp.mem_train_ctx;
	/* A repeated size or page offset must still be written on every call. */
	ctx->c2p_train_data_offset = ctx->p2c_train_data_offset = ctx->train_data_size = ~0ULL;
	sample.gmc.mc_vram_size = bytes;
	amdgpu_ttm_training_data_block_init(&sample, reserved);
	*c2p = ctx->c2p_train_data_offset;
	*p2c = ctx->p2c_train_data_offset;
	*count = ctx->train_data_size;
}
