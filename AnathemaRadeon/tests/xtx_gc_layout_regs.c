// SPDX-License-Identifier: MIT
// Check the byte offsets and write widths used by the C8 discovery fixture.
#include <stddef.h>
#include <stdint.h>

#define DECLARE_FLEX_ARRAY(t, n) struct { struct { } pad_##n; t n[]; }
#define LITTLEENDIAN_CPU 1
#define __packed __attribute__((packed))
#include "amd/discovery.h"
#include "amd/soc15_hw_ip.h"
#undef __packed
#undef LITTLEENDIAN_CPU
#undef DECLARE_FLEX_ARRAY

#define CHECK_FIELD(type, member, pos, bytes) \
	_Static_assert(offsetof(type, member) == (pos), #type "." #member " offset"); \
	_Static_assert(sizeof(((type *)0)->member) == (bytes), #type "." #member " size")

_Static_assert(GC_HWID == 11 && SDMA0_HWID == 42 && SDMA1_HWID == 43, "C8 engine IDs");
_Static_assert(MMHUB_HWID == 34 && DMU_HWID == 271, "C8 hub and display IDs");
CHECK_FIELD(ip_v3, hw_id, 0, 2);
CHECK_FIELD(ip_v3, instance_number, 2, 1);
CHECK_FIELD(ip_v3, num_base_address, 3, 1);
CHECK_FIELD(ip_v3, revision, 6, 1);
_Static_assert(offsetof(ip_v3, base_address) == 8, "v3 segment offset");
_Static_assert(sizeof(((ip_v3 *)0)->base_address[0]) == 4, "v3 segment size");
_Static_assert(sizeof(harvest_table) == 136, "harvest size");
CHECK_FIELD(harvest_table, list[0].hw_id, 8, 2);
CHECK_FIELD(harvest_table, list[0].number_instance, 10, 1);
CHECK_FIELD(harvest_table, list[1].hw_id, 12, 2);

_Static_assert(GC_TABLE_ID == 0x4347, "GC table ID");
_Static_assert(sizeof(struct gc_info_v1_2) == 132, "GC v1.2 table size");
_Static_assert(sizeof(struct gpu_info_header) == 12, "GPU info header size");
CHECK_FIELD(struct gc_info_v1_2, header, 0, 12);
CHECK_FIELD(struct gc_info_v1_2, header.table_id, 0, 4);
CHECK_FIELD(struct gc_info_v1_2, header.version_major, 4, 2);
CHECK_FIELD(struct gc_info_v1_2, header.version_minor, 6, 2);
CHECK_FIELD(struct gc_info_v1_2, header.size, 8, 4);

CHECK_FIELD(struct gc_info_v1_2, gc_num_se, 12, 4);
CHECK_FIELD(struct gc_info_v1_2, gc_num_wgp0_per_sa, 16, 4);
CHECK_FIELD(struct gc_info_v1_2, gc_num_wgp1_per_sa, 20, 4);
CHECK_FIELD(struct gc_info_v1_2, gc_num_rb_per_se, 24, 4);
CHECK_FIELD(struct gc_info_v1_2, gc_num_gl2c, 28, 4);
CHECK_FIELD(struct gc_info_v1_2, gc_wave_size, 56, 4);
CHECK_FIELD(struct gc_info_v1_2, gc_num_sc_per_se, 72, 4);
CHECK_FIELD(struct gc_info_v1_2, gc_num_sa_per_se, 76, 4);
CHECK_FIELD(struct gc_info_v1_2, gc_num_packer_per_sc, 80, 4);
CHECK_FIELD(struct gc_info_v1_2, gc_num_gl2a, 84, 4);
CHECK_FIELD(struct gc_info_v1_2, gc_num_tcp_per_sa, 88, 4);
CHECK_FIELD(struct gc_info_v1_2, gc_num_sdp_interface, 92, 4);
CHECK_FIELD(struct gc_info_v1_2, gc_num_tcps, 96, 4);
CHECK_FIELD(struct gc_info_v1_2, gc_num_tcp_per_wpg, 100, 4);
CHECK_FIELD(struct gc_info_v1_2, gc_num_sqc_per_wgp, 108, 4);
CHECK_FIELD(struct gc_info_v1_2, gc_gl1c_per_sa, 120, 4);
CHECK_FIELD(struct gc_info_v1_2, gc_gl2c_per_gpu, 128, 4);

// Directory positions are relative to the start of the binary.
_Static_assert(sizeof(table_info) == 8, "directory entry size");
_Static_assert(IP_DISCOVERY == 0, "IP directory index");
_Static_assert(GC == 1, "GC directory index");
CHECK_FIELD(binary_header, table_list[IP_DISCOVERY], 12, 8);
CHECK_FIELD(binary_header, table_list[IP_DISCOVERY].offset, 12, 2);
CHECK_FIELD(binary_header, table_list[IP_DISCOVERY].checksum, 14, 2);
CHECK_FIELD(binary_header, table_list[IP_DISCOVERY].size, 16, 2);
CHECK_FIELD(binary_header, table_list[IP_DISCOVERY].padding, 18, 2);
CHECK_FIELD(binary_header, table_list[GC], 20, 8);
CHECK_FIELD(binary_header, table_list[GC].offset, 20, 2);
CHECK_FIELD(binary_header, table_list[GC].checksum, 22, 2);
CHECK_FIELD(binary_header, table_list[GC].size, 24, 2);
CHECK_FIELD(binary_header, table_list[GC].padding, 26, 2);
