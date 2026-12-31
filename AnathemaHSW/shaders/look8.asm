// Test only (bdw-marks), Broadwell: counts its registers g2 to g127 that hold g1.0 in any dword, before it uses any. make.sh puts
// look8_slm.asm (for the groups that own a subslice's local memory) and look8_end.asm behind it. Count: g1.5, of dwords in local memory: g1.6.
// g0 thread header, g1 constants: value to look for, 0x5a5a5a5a, looks, last group, turns to rest. SPDX-License-Identifier: MIT
mov(2)          g1.5<1>UD       0UD                             { align1 WE_all 1N };
mov(1)          a0<1>UW         64UW                            { align1 WE_all 1N };
mov(1)          g1.7<1>D        126D                            { align1 WE_all 1N };
cmp.z.f0.0(8)   null<1>UD       g[a0]<8,8,1>UD  g1<0,1,0>UD     { align1 WE_all 1Q };
(+f0.0.any8h) add(1) g1.5<1>UD  g1.5<0,1,0>UD   1UD             { align1 WE_all 1N };
add(1)          a0<1>UW         a0<0,1,0>UW     32UW            { align1 WE_all 1N };
add.nz.f0.0(1)  g1.7<1>D        g1.7<0,1,0>D    -1D             { align1 WE_all 1N };
(+f0.0) jmpi(1) -80D                                            { align1 WE_all 1N };
