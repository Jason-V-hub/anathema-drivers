# The pretend Cezanne

amdgpu as the kext has it, running as an ordinary Linux program on a model of the Vega in a Ryzen 5000 APU (1002:1638). No chip, no macOS, seconds
per try. It shows whether the driver does its part right: order, tables, rings, clean-up, what a program can and can't do. It doesn't show
shaders, timing, or whether the real chip agrees with the model.

    DRMKMOD=... FBSD_SYS=.../sys python3 -I build.py --chip-test OUT
    XB_FIRMWARE_DIR=FW radeontrace=0 OUT/cez STAGE[,unload]                     # FW: fetch_firmware.py FW green_sardine
    XB_FIRMWARE_DIR=FW radeontrace=0 radeonapps=1 OUT/cez sdma TEST

It ends with `cez ...: ok` and status 0. Every register and doorbell access traps (the BARs have no access rights), so nothing gets past the model.
Errors (`CHIP ERROR`, with the code places that led there; `llvm-symbolizer -e OUT/cez`): a register that doesn't exist or has no power, a write to the display that a flip, a CRC or the backlight doesn't need,
an address outside the driver's memory, a page table that points outside, a translation used after its page was given back or without an
invalidation, a ring entry read before it was written, a write pointer inside a packet, a queue without firmware, an SMU message sent too early.

| Test | What it shows |
|---|---|
| `prog`, `spaces` | programs' work on every queue; two programs don't meet, the driver's registers are out of reach |
| `compute` | a real shader (GCN 5 code) on the graphics and four compute rings; the model knows what this one does, a real chip runs it |
| `register`, `stray` | one program uses a register it may not set, or its shader an address it has not mapped: the others must go on. `register` needs the reset of the graphics block (xkpi_block.c) |
| `again` | the same 100 times, with another program's work before, behind and beside it. What stands behind it on the graphics ring runs again, and nobody waits for the time-out |
| `reggfx`, `regcomp`, `straygfx`, `straycomp` | one of these at a time, for a real chip |
| `alias`, `closed`, `length` | a buffer given back is nobody else's while the program or the GPU can still reach it; a wrong length or address is refused |
| `endless`, `stubborn`, `stuck`, `double`, `queue` | a job that never ends: ended by its waves, by a reset of the ring; two in a row; what others have on the same queue behind it runs after the reset |
| `lost` | nothing helps: programs are told, nobody claims a reset |
| `exit`, `hog` | a program dies with work under way; one program's share of the memory |
| `fuzz`, `work` | random calls, and calls that are nearly right (`CEZ_SEED`, `CEZ_CALLS`) |

`CEZ_BREAK` (cez.h) sets from the start what the chip shall not do; 4 = the power controller never answers, 8 = the reset of the graphics block changes nothing.

| File | |
|---|---|
| `cez.c`, `cez_cp.c` | the chip: registers, page tables, interrupts, PSP, SMU; the command processors. No dependency on the test: a QEMU device uses the same files |
| `cez_dcn.c` | the display: one lit pipe with its frame count, flips, CRC, backlight and faults. Every rule names its place in AMD's code |
| `cez_dcn_test.c`, `cez_dcn_mutants.h` | its own test, without a driver, on a clock set by hand; then every rule broken on purpose and every switch dead: each must be noticed |
| `gen_regs.py` | the list of registers, from AMD's MIT-licensed headers, at build time |
| `cez_host.c` | the machine: memory, BARs, interrupt, programs' mappings. Pages the kernel or a program still maps make it panic as macOS does |
| `cez_vbios.c` | a BIOS image with nothing in it but what amdgpu asks for |
| `cez_progs.c`, `cez_test.c` | the programs, main |
| `cez_mac.c` | the same programs in macOS, against the kext, with the model as a QEMU device |

## The panel

`CEZ_PANEL="name=value,..."` sets faults from the start, `cez_panel_set` at run time: `noflip=N` (-1 for good), `nocount=1|2`, `gone=1`, `goneflip=N`, `gonehalf=1`, `underflow=BITS`,
`dark=1|2|3`, `s3=0..3`, `s3bl=1`, `wake=1`, `nobl=1`; `hz=`, `vstartup=`, `fbbase=`, `count=`, `immediate=`, `blframe=`, `blaux=`, `blus=` light it anew. A name it doesn't know is refused.
The last line of a run says what the panel did (`panel: lit=1 vram=... flips=... latched=... errors=0`). Flips may only go to the firmware's picture and to the screens the driver names in its
log line `guard: N screens of ... bytes for flips at VRAM ...`; the model reads that line while it runs.

The display's own test, seconds, no firmware and no kernel sources needed (`regs` = what gen_regs.py writes):

    clang -fsanitize=address,undefined -DCEZ_MUTANTS -I. -Iregs -o dcntest cez.c cez_cp.c cez_dcn.c cez_dcn_test.c && ./dcntest

A flip lands at VUPDATE, the frame count rises at the start of vsync: a count that went up doesn't say that the flip has landed.

Block versions and register bases are those Linux shows for a real Ryzen 9 5900HX. Two things are deduced from what amdgpu expects, and not from a document: WAIT_REG_MEM
with a write compares under its mask, and WRITE_DATA to destination 8 (the save area) is ignored.
