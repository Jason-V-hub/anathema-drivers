// names.h: the same sources make two kexts, AnathemaHSW and AnathemaBDW (../AnathemaBDW/build.sh, HGT_GEN 8). What the log, the boot arguments and anx_off call each of them.
// The classes get their names in the build scripts. SPDX-License-Identifier: MIT
#pragma once
#include "hgt.h"
#if HGT_GEN == 8
#ifdef HGT_MARKS_TEST_NEVER_SHIP
#define HSW_NAME "AnathemaBDW-MARKS-TEST-NEVER-SHIP"
#else
#define HSW_NAME "AnathemaBDW"
#endif
#define HSW_ARG "anbdw3d"
#define HSW_LEFT_OUT anxOff("bdw")   // the end of the kext's id: the loader takes the name from a panic (panicloop.rs)
#else
#define HSW_NAME "AnathemaHSW"
#define HSW_ARG "anhsw"
#define HSW_LEFT_OUT anxOff("hsw")
#endif
