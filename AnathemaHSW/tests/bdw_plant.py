#!/usr/bin/env python3
# Plants one defect after the other into a copy of the engine: bdw_test must fail with each. OUT = a folder for the copies and programs
import os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
here = os.path.dirname(os.path.abspath(__file__)); out = os.environ["OUT"]; src = open(here + "/../hgt.cpp").read()
plants = [
 ("copy writable", "on ? pteRO(", "on ? pteOf("),
 ("copy stays mapped", "\tshow(h, j.s, j.copyPage, j.shown, false);\n", ""),
 ("ring's part shown", "j.shown = c->pages ? c->progAt / 1024 - c->at : 0;", "j.shown = c->pages ? c->progAt / 1024 - c->at + 1 : 0;"),
 ("piece not emptied", "{ __builtin_memset(h->chunk[i].cpu, 0, 256 * 4096); h->chunkOf[i] = s; }", "h->chunkOf[i] = s;"),
 ("pieces shared", "k = h->copyUsed[i] || (o != s && !(fresh && !o)) ? 0", "k = h->copyUsed[i] || (o && !o->open) ? 0"),
 ("TLB kept", "PC_GLOBAL_GTT | PC_TLB_INV |", "PC_GLOBAL_GTT |"),
 ("directories not loaded", "\tfor (uint32_t n = 4; n--;) {\n\t\tput(o, MI(OP_LRI, 1));", "\tfor (uint32_t n = 0; n--;) {\n\t\tput(o, MI(OP_LRI, 1));"),
 ("high half of a directory forgotten", "put(o, (uint32_t)(ppDir(s, n) >> 32));", "put(o, 0);"),
 ("reset without asking", "\tif (ok) {\n\t\twr(h, RESET_CTL", "\tif (false) {\n\t\twr(h, RESET_CTL"),
 ("reset although not ready", "\t\tif (!ok) { LOG(h, \"the engine isn't ready", "\t\tif (!ok) { ok = true; LOG(h, \"the engine isn't ready"),
 ("privileged batch", "cmd != (MI(OP_BATCH_START, 1) | MI_BATCH_PPGTT)", "false"),
 ("batch outside of the copy", "p.prog[i + 1] < HGT_COPY_VA + c->at * 4096", "false"),
 ("start's own client left in the global table", "\tif (!h->stuck) { for (uint32_t k = 0; k < HGT_CTX_PAGES", "\tif (false) { for (uint32_t k = 0; k < HGT_CTX_PAGES"),
 ("pipe control of Haswell's length", "put(o, 0); put(o, v); put(o, 0); }\nvoid srm", "put(o, 0); put(o, v); }\nvoid srm"),
 ("client maps into the copies", "va >= HGT_VA_SIZE || pages > (HGT_VA_SIZE - va) >> 12) return HGT_EINVAL;\n\tfor (uint32_t i", "false) return HGT_EINVAL;\n\tfor (uint32_t i"),
]
def run(i):
	name, a, b = plants[i]
	if src.count(a) != 1: return name, "NOT PLANTED (%d places)" % src.count(a)
	f = "%s/plant%d.cpp" % (out, i); exe = "%s/plant%d" % (out, i)
	open(f, "w").write(src.replace(a, b))
	c = subprocess.run(["nice", "-n", "39", "c++", "-std=gnu++17", "-g", "-O1", "-w", "-DHGT_GEN=8", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined", here + "/bdw_test.cpp", f, "-I" + here + "/..", "-o", exe], capture_output=True, text=True)
	if c.returncode: return name, "NOT BUILT " + c.stderr[:300]
	try: r = subprocess.run([exe], capture_output=True, text=True, timeout=300)
	except subprocess.TimeoutExpired: return name, "caught (never ends)"
	line = next((l for l in (r.stdout + r.stderr).splitlines() if "FAILED" in l or "ERROR" in l or "runtime error" in l), "")
	return name, "caught: " + line[:110] if r.returncode else "MISSED"
missed = 0
with ThreadPoolExecutor(12) as p:
	for name, r in p.map(run, range(len(plants))): print("%-45s %s" % (name, r)); missed += not r.startswith("caught")
print("%d planted, %d missed" % (len(plants), missed)); sys.exit(missed != 0)
