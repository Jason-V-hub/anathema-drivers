#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Takes the rules out of AnathemaIntelSpeed one at a time; test_driver.sh must fail each time."""
import os, shutil, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
D = Path(__file__).resolve().parent
H, C = "speed.h", "AnathemaIntelSpeed.cpp"
M = [
    (H, "    if (r1[2] >> 31) return c;", ""),
    (H, "(r1[0] >> 8 & 0xf) != 6 || ", ""),
    (H, "!(r1[2] >> 7 & 1) || ", ""),
    (H, " || !(r6[2] & 1)", ""),
    (H, "for (uint8_t k : older) c.steps |= k == model", "for (uint8_t k : older) c.steps = true"),
    (H, "for (uint8_t k : newer) c.steps |= k == model", "for (uint8_t k : newer) c.steps = true"),
    (H, "    for (uint8_t k : newer) c.steps |= k == model;\n", ""),
    (H, "c.tried = c.steps && !c.hwp", "c.tried = c.steps"),
    (H, "c.tried = c.steps && !c.hwp", "c.tried = !c.hwp"),
    (H, "c.tried = c.steps && !c.hwp", "c.tried = false"),
    (H, "noTurbo && guaranteed ? guaranteed : highest", "highest"),
    (H, "if (!lowest || highest < lowest || guaranteed > highest || top < lowest) return 0;", ""),
    (H, "~0x7ff00ffffffull", "~0xffffffffull"),
    (H, "~0x7ff00ffffffull", "~0xffffffull"),
    (H, " && !(now >> 16 & 0xff) && !(now >> 42 & 1)", ""),
    (H, "    if (!want) return kHwpOdd;\n", ""),
    (H, "    if (!(misc & kStepsOn)) return kStepOff;\n", ""),
    (H, "!efficient || ", ""),
    (H, "efficient > base || ", ""),
    (H, "base > one || ", ""),
    (H, " || one > 80", ""),
    (H, "misc & kNoTurbo ? base : one", "one"),
    (H, "now < efficient ? base : now", "now"),
    (H, "s->idle >= s->busy ? kStepRight : kStepGood", "kStepGood"),
    (H, " || !m.read(kMsrMperf, &mperf)) return", ") return"),
    (H, "(old & ~0xffffull) | ", ""),
    (H, "if (freq > top) freq = top;", ""),
    (H, "if (freq < floor) freq = floor;", ""),
    (H, "load < kIdleMark && ", "false && "),
    (H, "load > kRunningMark", "load > 1"),
    (H, "quiet > kQuietPolls ? kQuietMs : kPollMs", "kPollMs"),
    (H, "if (first) return 0;", ""),
    (H, "!tsc || t <= tsc || m < mperf", "false"),
    (C, "n >= 0 && n < kMaxCpus", "n >= 0 && n < 200"),
    (C, "s.many || s.result[kHwpRefused]", "s.many"),
    (C, "s.many || good != s.cpus || !same", "s.many || good != s.cpus"),
    (C, "s.many || good != s.cpus || !same", "s.many || !same"),
    (C, "s.many || good != s.cpus || !same", "good != s.cpus - s.many || !same"),
    (C, "    if (!s.result[kStepGood]) {", "    if (0) {"),
    (C, "governed && !asleep", "governed"),
    (C, "bool failed = s.failed;", "bool failed = false;"),
    (C, "round(stepSet); failed = s.failed;", "round(stepSet);"),
    (C, "            round(stepRestore);\n", ""),
    (C, "            governed = false;\n        } else", "        } else"),
    (C, "if (off || ", "if ("),
    (C, "off = given && !arg", "off = !arg"),
    (C, "asked = given && arg == 1", "asked = given"),
    (C, "asked = given && arg == 1", "asked = true"),
    (C, "!s.kind.tried && !asked", "0"),
    (C, "!s.kind.tried && !asked", "!s.kind.tried"),
    (C, "!s.kind.tried && !asked", "!asked"),
    (C, "    if (saidNo) return false;\n", ""),
    (C, "        saidNo = ready;\n", ""),
    (C, ' || anxOff("intelspeed")', ""),
    (C, "r[1] != 0x756e6547 || ", ""),
    (C, "if (timer && loop)", "if (timer)"),
    (C, "    if (lock) IOLockFree(lock);\n", ""),
    (C, "    PMstop();\n", ""),
    (C, "round(s.kind.hwp ? hwpRestore : stepRestore);", ""),
    (C, "s.kind.hwp ? hwpRestore : stepRestore", "stepRestore"),
    (C, "        timer->cancelTimeout();\n        if (governed)", "        if (governed)"),
    (C, "if (governed) round(stepRestore);", ""),
    (C, "if (s.kind.hwp) setHwp(false);", "if (s.kind.hwp) ;"),
    (C, "(governed = lookAtSteps(false))", "governed"),
    (C, "    if (governed) timer->setTimeoutMS(kPollMs);\n    return true;", "    return true;"),
    (C, "s->ratio > c->steps.idle ? s->ratio : c->steps.idle", "s->ratio"),
]
def one(m):
    f, old, new = m
    with tempfile.TemporaryDirectory(dir=os.getenv("TMPDIR")) as t:
        t = Path(t); shutil.copytree(D, t / D.name); shutil.copytree(D.parent / "shared", t / "shared")
        p = t / D.name / f; s = p.read_text()
        if s.count(old) != 1: return f"{f}: {s.count(old)} places, not one: {old}"
        p.write_text(s.replace(old, new))
        r = subprocess.run([t / D.name / "test_driver.sh"], capture_output=True, text=True, timeout=300)
        if "error:" in r.stderr and "runtime error:" not in r.stderr and "Sanitizer" not in r.stderr: return f"doesn't compile: {old} -> {new}\n{r.stderr[:300]}"
        return None if r.returncode else f"NOT NOTICED: {f}: {old} -> {new}"
with ThreadPoolExecutor(int(os.getenv("JOBS", "4"))) as pool: out = [x for x in pool.map(one, M) if x]
print("\n".join(out + [f"intel speed: {len(M) - len(out)} of {len(M)} changes noticed"]))
sys.exit(bool(out))
