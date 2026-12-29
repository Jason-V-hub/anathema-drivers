// The render commands that bdw_sim.h can pass over instead of refusing (Sim::skip, tests/qemu only: `plant=skip`), so that a real driver's batches run to their end in a macOS without a chip.
// Nothing here draws or computes. Length and name: Mesa's genxml (MIT), file and line beside each; the lengths are the same as in the checker's list (hgt_parse.cpp, renderLen and kLen78 for Gen8),
// and only commands of that list are here. 0: the command says its own length, in the form that renderLen asks for. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>

struct SkipCmd { uint16_t cmd; uint8_t len; const char *name, *from; };
static const SkipCmd kSkip[] = {
	{0x6101, 16, "STATE_BASE_ADDRESS", "gen80:2741"}, {0x680b, 1, "3DSTATE_VF_STATISTICS", "gen45:446"}, {0x6904, 1, "PIPELINE_SELECT", "gen70:2778"},
	{0x7000, 9, "MEDIA_VFE_STATE", "gen80:1669"}, {0x7001, 4, "MEDIA_CURBE_LOAD", "gen60:975"}, {0x7002, 4, "MEDIA_INTERFACE_DESCRIPTOR_LOAD", "gen60:994"},
	{0x7004, 2, "MEDIA_STATE_FLUSH", "gen80:1659"}, {0x7105, 15, "GPGPU_WALKER", "gen80:1514"}, {0x7804, 3, "3DSTATE_CLEAR_PARAMS", "gen80:537"},
	{0x7805, 8, "3DSTATE_DEPTH_BUFFER", "gen80:630"}, {0x7806, 5, "3DSTATE_STENCIL_BUFFER", "gen80:1229"}, {0x7807, 5, "3DSTATE_HIER_DEPTH_BUFFER", "gen80:863"},
	{0x7808, 0, "3DSTATE_VERTEX_BUFFERS", "gen40:754"}, {0x7809, 0, "3DSTATE_VERTEX_ELEMENTS", "gen40:764"}, {0x780a, 5, "3DSTATE_INDEX_BUFFER", "gen80:912"},
	{0x780c, 2, "3DSTATE_VF", "gen75:1085"}, {0x780d, 2, "3DSTATE_MULTISAMPLE", "gen80:927"}, {0x780e, 2, "3DSTATE_CC_STATE_POINTERS", "gen80:528"},
	{0x780f, 2, "3DSTATE_SCISSOR_STATE_POINTERS", "gen60:701"}, {0x7810, 9, "3DSTATE_VS", "gen80:1354"}, {0x7811, 10, "3DSTATE_GS", "gen80:796"},
	{0x7812, 4, "3DSTATE_CLIP", "gen80:546"}, {0x7813, 4, "3DSTATE_SF", "gen80:1178"}, {0x7814, 2, "3DSTATE_WM", "gen80:1396"},
	{0x7815, 11, "3DSTATE_CONSTANT_VS", "gen80:621"}, {0x7816, 11, "3DSTATE_CONSTANT_GS", "gen80:594"}, {0x7817, 11, "3DSTATE_CONSTANT_PS", "gen80:612"},
	{0x7818, 2, "3DSTATE_SAMPLE_MASK", "gen80:1096"}, {0x7819, 11, "3DSTATE_CONSTANT_HS", "gen80:603"}, {0x781a, 11, "3DSTATE_CONSTANT_DS", "gen80:585"},
	{0x781b, 9, "3DSTATE_HS", "gen80:874"}, {0x781c, 4, "3DSTATE_TE", "gen70:1161"}, {0x781d, 9, "3DSTATE_DS", "gen80:662"},
	{0x781e, 5, "3DSTATE_STREAMOUT", "gen80:1241"}, {0x781f, 4, "3DSTATE_SBE", "gen80:1141"}, {0x7820, 12, "3DSTATE_PS", "gen80:940"},
	{0x7821, 2, "3DSTATE_VIEWPORT_STATE_POINTERS_SF_CLIP", "gen70:1239"}, {0x7823, 2, "3DSTATE_VIEWPORT_STATE_POINTERS_CC", "gen70:1231"}, {0x7824, 2, "3DSTATE_BLEND_STATE_POINTERS", "gen80:519"},
	{0x7826, 2, "3DSTATE_BINDING_TABLE_POINTERS_VS", "gen70:439"}, {0x7827, 2, "3DSTATE_BINDING_TABLE_POINTERS_HS", "gen70:423"}, {0x7828, 2, "3DSTATE_BINDING_TABLE_POINTERS_DS", "gen70:407"},
	{0x7829, 2, "3DSTATE_BINDING_TABLE_POINTERS_GS", "gen70:415"}, {0x782a, 2, "3DSTATE_BINDING_TABLE_POINTERS_PS", "gen70:431"}, {0x782b, 2, "3DSTATE_SAMPLER_STATE_POINTERS_VS", "gen70:959"},
	{0x782c, 2, "3DSTATE_SAMPLER_STATE_POINTERS_HS", "gen70:943"}, {0x782d, 2, "3DSTATE_SAMPLER_STATE_POINTERS_DS", "gen70:927"}, {0x782e, 2, "3DSTATE_SAMPLER_STATE_POINTERS_GS", "gen70:935"},
	{0x782f, 2, "3DSTATE_SAMPLER_STATE_POINTERS_PS", "gen70:951"}, {0x7830, 2, "3DSTATE_URB_VS", "gen80:1303"}, {0x7831, 2, "3DSTATE_URB_HS", "gen80:1293"},
	{0x7832, 2, "3DSTATE_URB_DS", "gen80:1273"}, {0x7833, 2, "3DSTATE_URB_GS", "gen80:1283"}, {0x7849, 3, "3DSTATE_VF_INSTANCING", "gen80:1313"},
	{0x784a, 2, "3DSTATE_VF_SGVS", "gen80:1323"}, {0x784b, 2, "3DSTATE_VF_TOPOLOGY", "gen80:1346"}, {0x784c, 2, "3DSTATE_WM_CHROMAKEY", "gen80:1452"},
	{0x784d, 2, "3DSTATE_PS_BLEND", "gen80:997"}, {0x784e, 3, "3DSTATE_WM_DEPTH_STENCIL", "gen80:1460"}, {0x784f, 2, "3DSTATE_PS_EXTRA", "gen80:1013"},
	{0x7850, 5, "3DSTATE_RASTER", "gen80:1038"}, {0x7851, 11, "3DSTATE_SBE_SWIZ", "gen80:1165"}, {0x7852, 5, "3DSTATE_WM_HZ_OP", "gen80:1485"},
	{0x7900, 4, "3DSTATE_DRAWING_RECTANGLE", "gen75:485"}, {0x7908, 3, "3DSTATE_LINE_STIPPLE", "gen70:766"}, {0x790a, 3, "3DSTATE_AA_LINE_PARAMETERS", "gen80:491"},
	{0x7912, 2, "3DSTATE_PUSH_CONSTANT_ALLOC_VS", "gen75:866"}, {0x7913, 2, "3DSTATE_PUSH_CONSTANT_ALLOC_HS", "gen75:848"}, {0x7914, 2, "3DSTATE_PUSH_CONSTANT_ALLOC_DS", "gen75:830"},
	{0x7915, 2, "3DSTATE_PUSH_CONSTANT_ALLOC_GS", "gen75:839"}, {0x7916, 2, "3DSTATE_PUSH_CONSTANT_ALLOC_PS", "gen75:857"}, {0x7917, 0, "3DSTATE_SO_DECL_LIST", "gen70:1106"},
	{0x7918, 8, "3DSTATE_SO_BUFFER", "gen80:1213"}, {0x791c, 9, "3DSTATE_SAMPLE_PATTERN", "gen80:1104"}, {0x7a00, 6, "PIPE_CONTROL", "gen80:2700"},
	{0x7b00, 7, "3DPRIMITIVE", "gen75:373"},
};
// 0: neither list knows it, or not in this length
inline uint32_t skipLen(uint32_t h, const SkipCmd **what)
{
	for (const SkipCmd &s : kSkip) {
		if (s.cmd != h >> 16) continue;
		*what = &s;
		const uint32_t n = (h & 0xff) + 2, m = (h & 0x1ff) + 2;
		if (s.len == 1) return 1;
		if (s.len) return s.len == n ? n : 0;
		if (s.cmd == 0x7808) return n >= 5 && n <= 1 + 4 * 33 && n % 4 == 1 ? n : 0;
		if (s.cmd == 0x7809) return n >= 3 && n <= 1 + 2 * 34 && n % 2 == 1 ? n : 0;
		return s.cmd == 0x7917 && m >= 3 && m <= 3 + 2 * 128 && m % 2 == 1 ? m : 0;
	}
	return 0;
}
