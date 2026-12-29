// Test only (bdw-marks), Broadwell: counts the dwords of the group's 64 KB of shared local memory that hold g1.0 into g1.6, and writes 1 + count to
// dword [0x410 + subslice + 4 * slice] of buffer 0. After slm_look.asm. SPDX-License-Identifier: MIT
mov(8)          g20<1>UW        0x76543210V                     { align1 WE_all 1Q };
shl(8)          g2<1>UD         g20<8,8,1>UW    4UD             { align1 WE_all 1Q };
add(8)          g3<1>UD         g2<8,8,1>UD     128UD           { align1 WE_all 1Q };
mov(16)         g22<1>UD        0UD                             { align1 WE_all 1H };
mov(1)          g21<1>D         256D                            { align1 WE_all 1N };
send(16)        g4<1>UW         g2<8,8,1>UD     0x048050fe
                            dp data 1 MsgDesc: ( DC untyped surface read, SLM, SIMD16, 4 channels) mlen 2 rlen 8 { align1 WE_all 1H };
add(16)         g2<1>UD         g2<8,8,1>UD     256UD           { align1 WE_all 1H };
cmp.z.f0.0(16)  null<1>UD       g4<8,8,1>UD     g1<0,1,0>UD     { align1 WE_all 1H };
(+f0.0) add(16) g22<1>UD        g22<8,8,1>UD    1UD             { align1 WE_all 1H };
cmp.z.f0.0(16)  null<1>UD       g6<8,8,1>UD     g1<0,1,0>UD     { align1 WE_all 1H };
(+f0.0) add(16) g22<1>UD        g22<8,8,1>UD    1UD             { align1 WE_all 1H };
cmp.z.f0.0(16)  null<1>UD       g8<8,8,1>UD     g1<0,1,0>UD     { align1 WE_all 1H };
(+f0.0) add(16) g22<1>UD        g22<8,8,1>UD    1UD             { align1 WE_all 1H };
cmp.z.f0.0(16)  null<1>UD       g10<8,8,1>UD     g1<0,1,0>UD     { align1 WE_all 1H };
(+f0.0) add(16) g22<1>UD        g22<8,8,1>UD    1UD             { align1 WE_all 1H };
add.nz.f0.0(1)  g21<1>D         g21<0,1,0>D     -1D             { align1 WE_all 1N };
(+f0.0) jmpi(1) -192D                                           { align1 WE_all 1N };
add(8)          g22<1>UD        g22<8,8,1>UD    g23<8,8,1>UD    { align1 WE_all 1Q };
add(4)          g22<1>UD        g22<4,4,1>UD    g22.4<4,4,1>UD  { align1 WE_all 1N };
add(2)          g22<1>UD        g22<2,2,1>UD    g22.2<2,2,1>UD  { align1 WE_all 1N };
add(1)          g1.6<1>UD       g22<0,1,0>UD    g22.1<0,1,0>UD  { align1 WE_all 1N };
shr(1)          g20<1>UD        sr0<0,1,0>UD    12UD            { align1 WE_all 1N };
and(1)          g20<1>UD        g20<0,1,0>UD    15UD            { align1 WE_all 1N };
shl(1)          g20<1>UD        g20<0,1,0>UD    2UD             { align1 WE_all 1N };
add(1)          g20<1>UD        g20<0,1,0>UD    0x1040UD        { align1 WE_all 1N };
mov(8)          g2<1>UD         g20<0,1,0>UD                    { align1 WE_all 1Q };
add(8)          g3<1>UD         g1.6<0,1,0>UD   1UD             { align1 WE_all 1Q };
send(8)         null<1>UW       g2<8,8,1>UD     0x04026e00
                            dp data 1 MsgDesc: ( DC untyped surface write, Surface = 0, SIMD8, 1 channel) mlen 2 rlen 0 { align1 WE_all 1Q };
