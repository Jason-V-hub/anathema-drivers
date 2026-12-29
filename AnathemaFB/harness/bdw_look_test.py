#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# bdw_look on made-up device folders: right numbers, a reason to stop for each odd machine, and not one byte written
import hashlib, os, struct, subprocess, sys, tempfile
here = os.path.dirname(os.path.abspath(__file__))
fails = 0
def check(ok, what):
    global fails
    if not ok: fails += 1; print("FAILED", what)
GOOD = {0x130040: 1 << 30 | 1 << 26, 0x46100: 1 << 29, 0x46104: 7 << 29, 0x46108: 7 << 29, 0x4610C: 7 << 29, 0x46110: 7 << 29,
    0xC7200: 0x80000008, 0xC7208: 2000 << 16 | 10, 0xC720C: 500 << 16 | 20, 0xC7210: 6, 0xC2014: 6, 0xC8250: 0x80000000, 0xC8254: 0x1000 << 16 | 0x800,
    0x6F400: 0x82220002, 0x7F008: 0xC0000000, 0x6F000: 1599 << 16 | 1439, 0x6F00C: 925 << 16 | 899, 0x6F040: 88750, 0x6F044: 270000,
    0x6001C: 1439 << 16 | 899, 0x70030: 0x50, 0x70180: 0x98000000, 0x70188: 5760, 0x7019C: 0x100000, 0x64000: 0x80000002, 0x64040: 0x80000300, 0x6F800: 0}
with tempfile.TemporaryDirectory() as T:
    exe = T + "/look"
    subprocess.run([os.environ.get("CXX", "c++"), "-std=gnu++17", "-O1", "-Wall", "-Wextra", "-Werror", here + "/bdw_look.cpp"] +
                   [f"{here}/../{f}.cpp" for f in ("idisp", "idisp_edid", "idisp_gen9")] + ["-o", exe], check=True)
    def run(mode="look", change={}, dev=0x1626, command=6, size=16 << 20, ptes=True):
        d = tempfile.mkdtemp(dir=T)
        open(d + "/vendor", "w").write("0x8086\n"); open(d + "/device", "w").write(f"{dev:#x}\n")
        cfg = bytearray(256); struct.pack_into("<H", cfg, 4, command); struct.pack_into("<H", cfg, 0x50, 0x2C0); open(d + "/config", "wb").write(cfg)
        with open(d + "/resource0", "wb") as f:
            f.truncate(size)
            for a, v in {**GOOD, **change}.items(): f.seek(a); f.write(struct.pack("<I", v))
            if ptes:
                for i in range(1266):
                    f.seek((8 << 20) + (256 + i) * 8); f.write(struct.pack("<Q", (0x7C000000 + i * 4096) | 1))
        os.chmod(d + "/resource0", 0o444)
        h = lambda: hashlib.sha256(open(d + "/resource0", "rb").read()).digest()
        a = h(); r = subprocess.run([exe, mode, d], capture_output=True, text=True, timeout=30)
        check(a == h(), "the registers changed")
        return r.returncode, r.stdout
    rc, o = run()
    for w in ("display clock 540000 kHz", "ports wired up: B C\n", "panel on, sequence 0, state 8; delays: up 2000, light on 10, light off 20, down 500", "PCH on, period 4096, on for 2048; CPU off",
              "pipe A, port A, mode 2, 2 lanes at 270000 kHz, 6 bpc (pipe: code 2, dither 1)", "1440x900 in 1600x926, 88750 kHz, 59901 mHz", "self refresh off",
              "1266 entries from 256 of 1048576, first 000000007c000001, 0 not valid, 0 jumps, low bits seen 001", "1 pipes running\nEND", "the power well is off"):
        check(w in o, "missing: " + w)
    check(rc == 0 and "transcoder A" not in o, f"rc {rc}, or an unpowered transcoder was read")
    check("transcoder A" in run(change={0x45404: 3 << 30})[1], "transcoder A not read with power")
    check("1266 not valid" in run(ptes=False)[1], "an empty table not noticed")
    check("self refresh ON" in run(change={0x6F800: 1 << 31})[1], "self refresh not seen")
    rc, o = run("probe")
    check(rc == 0 and "idProbe: takes it, pipe A, transcoder 3, port A, link kind 2, 1440x900, clock 540000 kHz, sets modes: no" in o, "probe: " + o[-300:])
    for why, kw in (("not an HD 6000", dict(dev=0x0412)), ("memory is switched off", dict(command=0)), ("smaller than 16 MB", dict(size=4 << 20, ptes=False)),
                    ("all ones", dict(change={0x130040: 0xffffffff})), ("no display clock", dict(change={0x130040: 1 << 30 | 1 << 21}))):
        rc, o = run(**kw)
        check(rc == 1 and "STOP: " in o and why in o and "END" not in o, f"{why}: rc {rc} {o[-150:]}")
        check("transcoder" not in o.replace("transcoders", ""), why + ": read on")
print("bdw_look:", "ok" if not fails else f"{fails} failures"); sys.exit(fails != 0)
