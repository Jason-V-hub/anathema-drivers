// Test only (bdw-marks), Broadwell: the end of look8.asm. Waits like clear8.asm until the last group runs (start flag at dword 0x400), so that no two groups had the
// same hardware thread (without that it leaves no mark), and writes 1 + count of registers to the thread's own dword, as clear8.asm does. SPDX-License-Identifier: MIT
mov(8)          g3<1>UD         g1.1<0,1,0>UD                   { align1 WE_all 1Q };
mov(8)          g2<1>UD         0x1000UD                        { align1 WE_all 1Q };
cmp.nz.f0.0(1)  null<1>UD       g0.1<0,1,0>UD   g1.3<0,1,0>UD   { align1 WE_all 1N };
(+f0.0) jmpi(1) 16D                                             { align1 WE_all 1N };
send(8)         null<1>UW       g2<8,8,1>UD     0x04026e00
                            dp data 1 MsgDesc: ( DC untyped surface write, Surface = 0, SIMD8, 1 channel) mlen 2 rlen 0 { align1 WE_all 1Q };
send(8)         g4<1>UW         g2<8,8,1>UD     0x02106e00
                            dp data 1 MsgDesc: ( DC untyped surface read, Surface = 0, SIMD8, 1 channel) mlen 1 rlen 1 { align1 WE_all 1Q };
cmp.z.f0.0(1)   null<1>UD       g4<0,1,0>UD     g1.1<0,1,0>UD   { align1 WE_all 1N };
(+f0.0) jmpi(1) 96D                                             { align1 WE_all 1N };
mov(1)          g5<1>UD         g1.4<0,1,0>UD                   { align1 WE_all 1N };
add.nz.f0.0(1)  g5<1>D          g5<0,1,0>D      -1D             { align1 WE_all 1N };
(+f0.0) jmpi(1) -32D                                            { align1 WE_all 1N };
add.nz.f0.0(1)  g1.2<1>D        g1.2<0,1,0>D    -1D             { align1 WE_all 1N };
(+f0.0) jmpi(1) -128D                                           { align1 WE_all 1N };
jmpi(1)         144D                                            { align1 WE_all 1N };
mov(1)          g6<1>UD         sr0<0,1,0>UD                    { align1 WE_all 1N };
shr(1)          g6.1<1>UD       g6<0,1,0>UD     5UD             { align1 WE_all 1N };
and(1)          g6.1<1>UD       g6.1<0,1,0>UD   0x7f8UD         { align1 WE_all 1N };
and(1)          g6<1>UD         g6<0,1,0>UD     7UD             { align1 WE_all 1N };
add(1)          g6<1>UD         g6<0,1,0>UD     g6.1<0,1,0>UD   { align1 WE_all 1N };
shl(1)          g6<1>UD         g6<0,1,0>UD     2UD             { align1 WE_all 1N };
mov(8)          g2<1>UD         g6<0,1,0>UD                     { align1 WE_all 1Q };
add(8)          g3<1>UD         g1.5<0,1,0>UD   1UD                 { align1 WE_all 1Q };
send(8)         null<1>UW       g2<8,8,1>UD     0x04026e00
                            dp data 1 MsgDesc: ( DC untyped surface write, Surface = 0, SIMD8, 1 channel) mlen 2 rlen 0 { align1 WE_all 1Q };
mov(8)          g127<1>UD       g0<8,8,1>UD                     { align1 WE_all 1Q };
send(8)         null<1>UW       g127<8,8,1>UD   0x82000010
                            thread_spawner MsgDesc: mlen 1 rlen 0           { align1 WE_all 1Q EOT };
