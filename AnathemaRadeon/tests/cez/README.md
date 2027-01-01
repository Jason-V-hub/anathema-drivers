# The pretend Cezanne

amdgpu as the kext has it, running as an ordinary Linux program on a model of the Vega in a Ryzen 5000 APU (1002:1638). No chip, no macOS, seconds
per try. It shows whether the driver does its part right: order, tables, rings, clean-up, what a program can and can't do. It doesn't show
shaders, timing, or whether the real chip agrees with the model.

    DRMKMOD=... FBSD_SYS=.../sys python3 -I build.py --chip-test OUT
    XB_FIRMWARE_DIR=FW radeontrace=0 OUT/cez STAGE[,unload]                     # FW: fetch_firmware.py FW green_sardine
    XB_FIRMWARE_DIR=FW radeontrace=0 radeonapps=1 OUT/cez sdma TEST

It ends with `cez ...: ok` and status 0. Every register and doorbell access traps (the BARs have no access rights), so nothing gets past the model.
Errors (`CHIP ERROR`, with the code places that led there; `llvm-symbolizer -e OUT/cez`): a register that doesn't exist or has no power, any write to the display,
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
| `sleepwait`, `offwait` | a job that has its VMID and waits for another program when the PC goes to sleep: it runs after waking, without a page fault, and no program is told of a reset |
| `sleeptwo`, `offtwo` | two programs' jobs behind each other on one ring when the PC goes to sleep (chip keeps its power, loses it): either, both or none hangs; and 24 programs whose jobs hang. What ends by itself is not put out, what hangs is, the PC sleeps and the GPU works after waking. CEZ_K: one case |
| `lost` | nothing helps: programs are told, nobody claims a reset |
| `counts` | the driver's count of finished jobs and of the time they took, in all and for each program |
| `exit`, `hog` | a program dies with work under way; one program's share of the memory |
| `exitlate` | the same with two endless jobs on one ring, the first freed 50 ms late (a busy PC): closing stays under a second. Without the look behind an ended job (`kill_heads`) it takes three, and the others wait five |
| `exitlive` | another program's running job is ahead of the hung one when its program closes: that one is not put out, the hung one goes as soon as it is through. Without asking again while closing (`xkpi_app_close`) it takes three seconds |
| `exitpair` | two programs with hung jobs on both kinds of ring close at the same moment, freed late: both are through in two seconds, a third one draws |
| `outlate` | as `exitlate`, but the program is out and keeps its connection: nobody is closing who could ask again |
| `vmid`, `reach`, `regread` | what one program's commands can name of another's: its address space, addresses nobody mapped for it, registers |
| `nonsense` | commands that are none, too long, not there, call themselves, or are the kernel's (`CEZ_K` 0 to 5) |
| `twinbuf` | whose buffer a twin may be: the same system program's, whole, mapped there now |
| `twincopy` | the program gives the buffer back, or dies, while the copy engine reads it, and others fill all the memory they get; then another buffer at the same address (`CEZ_K` 0 to 3: start there) |
| `twinlate` | the same for a copy that takes longer than anybody waits |
| `sleeptwin`, `offtwin` | twins over the PC's sleep, five times: the chip keeps its power, or loses it (`CEZ_TWINS=0`: the same without twins) |
| `leftover`, `wiped` | what a program finds of the one before it: in the shader units (the model plays the two shaders for this, only a real chip runs them), in memory |
| `apart` | the same while the other program's job is still at work, and that the units change hands only wiped. With `CEZ_NOWIPE=1` the driver leaves the wipe out: `leftover` and `apart` must fail |
| `seen` | whether a waiting job sees what the CPU writes: it must in uncached memory; in cached memory it is only said (the model: never) |
| `apart` | the driver's wipe between two programs: in place, complete, waited for, on both kinds of queue, after an end and a hang. That it empties the registers only `leftover` on a real chip shows |
| `flood`, `maps` | jobs without end; mappings without end, and lists of sync objects |
| `fuzz`, `work` | random calls, and calls that are nearly right (`CEZ_SEED`, `CEZ_CALLS`) |

`CEZ_DEVICE=15e7`: the chip says it is Barcelo, Cezanne's sister (`CEZ_DEVICE=15e7 tests/run.sh SRC OUT`: the whole list on it); `CEZ_VFCT`: the chip its BIOS table is for.

`CEZ_BREAK` (cez.h) sets from the start what the chip shall not do; 4 = the power controller never answers, 8 = the reset of the graphics block changes nothing.

| File | |
|---|---|
| `cez.c`, `cez_cp.c` | the chip: registers, page tables, interrupts, PSP, SMU; the command processors. No dependency on the test: a QEMU device uses the same files |
| `gen_regs.py` | the list of registers, from AMD's MIT-licensed headers, at build time |
| `cez_host.c` | the machine: memory, BARs, interrupt, programs' mappings. Pages the kernel or a program still maps make it panic as macOS does |
| `cez_vbios.c` | a BIOS image with nothing in it but what amdgpu asks for |
| `cez_progs.c`, `cez_test.c` | the programs, main |
| `cez_mac.c` | the same programs in macOS, against the kext, with the model as a QEMU device |
| `run_nochip.sh`, `nochip/` | `cez_mac.c` on a Linux host in a Mac without the chip: it has to say so |

Block versions and register bases are those Linux shows for a real Ryzen 9 5900HX. Two things are deduced from what amdgpu expects, and not from a document: WAIT_REG_MEM
with a write compares under its mask, and WRITE_DATA to destination 8 (the save area) is ignored.
