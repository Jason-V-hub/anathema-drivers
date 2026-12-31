#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The wipe's shaders (xkpi_wipe_code.h) on a model of one shader unit's registers: 4 SIMDs with 800 scalar and 256 x 64 vector registers and
10 slots each, 64 KiB of shared memory. The words are read back by llvm-mc, so a wrong word shows as another instruction. It proves what the
programs do, not what the chip does. Known of the chip and built in: a barrier for more than 16 waves never opens. Needs numpy and llvm-mc."""
import os, random, re, subprocess, sys, tempfile
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
NAMES = ['WIPE_V', 'WIPE_S', 'FILL_V', 'FILL_S', 'READ_V', 'READ_S', 'LOOSE_S']
NUMBER, PLACES, FOUND_S, FOUND_V = 0x40, 0x10000, 0x20000, 0x30000
UNIT = 5
ALL = 0xffffffffffffffff
DUMP = '''#include <stdio.h>
#include "xkpi_wipe_code.h"
int main(void) { static unsigned int c[8192]; struct wipe_at at = { %d, %d, %d, %d }; int k; unsigned int n, i;
for (k = 0; k < WIPE_CODES; k++) { n = wipe_code(k, c, &at); if (n * 4 > 4096) return 1; printf("=\\n"); for (i = 0; i < n; i++)
printf("0x%%02x 0x%%02x 0x%%02x 0x%%02x\\n", c[i] & 255, c[i] >> 8 & 255, c[i] >> 16 & 255, c[i] >> 24); } return 0; }'''


def programs():
    with tempfile.TemporaryDirectory() as d:
        open(d + '/d.c', 'w').write(DUMP % (NUMBER, PLACES, FOUND_S, FOUND_V))
        subprocess.run([os.environ.get('CC', 'cc'), '-Wall', '-Werror', '-I', HERE + '/..', d + '/d.c', '-o', d + '/d'], check=True)
        parts = subprocess.run([d + '/d'], check=True, capture_output=True, text=True).stdout.split('=\n')[1:]
    out = {}
    for name, words in zip(NAMES, parts):
        r = subprocess.run(['llvm-mc', '-disassemble', '-triple=amdgcn', '-mcpu=gfx90c', '--show-encoding'], input=words, capture_output=True, text=True)
        assert r.returncode == 0 and 'warning' not in r.stderr, name + ': ' + r.stderr[:300]
        prog, at = {}, 0
        for line in r.stdout.splitlines():
            m = re.match(r'\s+([a-z]\S+)\s*(.*?)\s*[;/]+ encoding: \[(.*)\]', line)
            if m:
                size = len(m[3].split(',')) // 4
                prog[at] = (re.sub('_e(32|64)$', '', m[1]), [a for a in re.split(r'[,\s]+', m[2]) if a], size)
                at += size
        assert at == words.count('\n'), name
        out[name] = prog
    # as it was until 2026-12-29: a barrier for 20 waves
    old = {0: ('s_barrier', [], 1)}
    old.update({a + 1: i for a, i in out['LOOSE_S'].items()})
    out['OLD_S'] = old
    return out


class Unit:
    def __init__(self, seed, slow):
        self.r, self.slow = random.Random(seed), slow
        self.s = np.zeros((4, 800), np.uint32)
        self.v = np.zeros((4, 256, 64), np.uint32)
        self.lds = np.zeros(16384, np.uint32)
        self.mem = np.zeros(0x20000, np.uint32)
        self.waves, self.taken = [], set()      # taken: slots that somebody else has
        self.number = 0

    def room(self, simd, ns, nv, more):
        mine = [w for w in self.waves + more if w.simd == simd]
        slots = [i for i in range(10) if (simd, i) not in self.taken and i not in [w.slot for w in mine]]

        def gap(size, need, used):
            at = 0
            for a, n in sorted(used):
                if a - at >= need:
                    break
                at = a + n
            return at if at + need <= size else None
        sb, vb = gap(800, ns, [(w.sb, w.ns) for w in mine]), gap(256, nv, [(w.vb, w.nv) for w in mine])
        return (slots[0], sb, vb) if slots and sb is not None and vb is not None else None

    def launch(self, prog, waves, ns, nv, inputs):
        group = []
        for i in range(waves):
            for simd in sorted(range(4), key=lambda x: len([w for w in self.waves + group if w.simd == x])):
                p = self.room(simd, ns, nv, group)
                if p:
                    group.append(Wave(self, prog, simd, p, ns, nv, i, group))
                    break
            else:
                return False
        for w in group:
            self.v[w.simd, w.vb] = np.arange(64) + 64 * w.nr
            if inputs:
                self.s[w.simd, w.sb:w.sb + 3] = 0x77
        self.waves += group
        return True

    def run(self, prog, groups=1, waves=4, ns=112, nv=256, inputs=False):
        """one dispatch and the wait for its end. False: it does not end"""
        left, idle = groups, 0
        while left or self.waves:
            moved = False
            if left and self.waves and self.r.random() >= self.slow:
                moved = True        # the next group comes later
            elif left and self.launch(prog, waves, ns, nv, inputs):
                left -= 1
            for w in list(self.waves):
                for _ in range(self.r.randrange(40)):
                    if not w.step():
                        break
                    moved |= not w.polling
                if w.ended:
                    self.waves.remove(w)
            idle = 0 if moved else idle + 1
            if idle > 200:
                self.waves = []
                return False
        return True

    def new(self):
        self.number += 1
        self.mem[NUMBER // 4] = self.number


class Wave:
    def __init__(self, u, prog, simd, place, ns, nv, nr, group):
        self.u, self.prog, self.simd, self.ns, self.nv, self.nr, self.group = u, prog, simd, ns, nv, nr, group
        self.slot, self.sb, self.vb = place
        self.pc, self.scc, self.m0, self.exec, self.ended, self.waits, self.polling = 0, 0, 0, ALL, False, False, False

    def reg(self, name):    # the physical place of a scalar register by name
        last = {'flat_scratch': 6, 'xnack_mask': 4, 'vcc': 2}
        m = re.match(r'(flat_scratch|xnack_mask|vcc)(_hi)?', name)
        i = self.ns - last[m[1]] + (1 if m[2] else 0) if m else int(re.match(r's\[?(\d+)', name)[1])
        assert i < self.ns, name
        return self.sb + i

    def get(self, a, wide=False):
        a = re.sub(r'lit\((.*)\)', r'\1', a)
        if re.match(r'-?(0x|\d)', a):
            return int(a, 0) & (ALL if wide else 0xffffffff)
        if a in ('m0', 'exec'):
            return getattr(self, a)
        i, s = self.reg(a), self.u.s[self.simd]
        return int(s[i]) | (int(s[i + 1]) << 32 if wide else 0)

    def put(self, a, x, wide=False):
        if a in ('m0', 'exec'):
            setattr(self, a, x)
            return
        i, s = self.reg(a), self.u.s[self.simd]
        s[i] = x & 0xffffffff
        if wide:
            s[i + 1] = x >> 32

    def vec(self, a):
        if a[0] == 'v' and a[1].isdigit():
            assert int(a[1:]) < self.nv
            return self.u.v[self.simd, self.vb + int(a[1:])]
        return np.full(64, self.get(a), np.uint32)

    def step(self):
        """one instruction. False: it waits, or has ended"""
        if self.ended:
            return False
        op, a, size = self.prog[self.pc]
        on = np.array([self.exec >> i & 1 for i in range(64)], bool)
        bits = lambda x: sum(1 << i for i in range(64) if x[i])
        if op == 's_barrier':
            self.waits = True
            if len(self.group) > 16 or not all(w.waits for w in self.group):
                return False
            # open: every wave of the group goes on
            for w in self.group:
                w.waits = False
                w.pc += size
            return True
        nxt = self.pc + size
        if op == 's_endpgm':
            self.ended = True
            return False
        elif op == 's_mov_b32':
            self.put(a[0], self.get(a[1]))
        elif op == 's_mov_b64':
            self.put(a[0], self.get(a[1], True), True)
        elif op == 's_getreg_b32':
            shift, width = int(a[2]), int(a[3].rstrip(')'))
            self.put(a[0], (UNIT << 8 | self.simd << 4 | self.slot | 6 << 24) >> shift & ((1 << width) - 1))
        elif op == 's_lshl_b32':
            self.put(a[0], self.get(a[1]) << self.get(a[2]) & 0xffffffff)
        elif op in ('s_add_u32', 's_addc_u32'):
            x = self.get(a[1]) + self.get(a[2]) + (self.scc if 'c_' in op else 0)
            self.put(a[0], x & 0xffffffff)
            self.scc = x >> 32
        elif op == 's_and_b64':
            x = self.get(a[1], True) & self.get(a[2], True)
            self.put(a[0], x, True)
            self.scc = int(x != 0)
        elif op == 's_cmp_eq_u64':
            self.scc = int(self.get(a[0], True) == self.get(a[1], True))
        elif op == 's_cmp_lg_u32':
            self.scc = int(self.get(a[0]) != self.get(a[1]))
        elif op == 's_cbranch_scc0':
            self.polling = not self.scc
            if not self.scc:
                nxt += (int(a[0]) ^ 0x8000) - 0x8000
        elif op in ('s_waitcnt', 's_sleep'):
            pass
        elif op == 'v_mov_b32':
            self.vec(a[0])[on] = self.vec(a[1])[on]
        elif op == 'v_lshlrev_b32':
            self.vec(a[0])[on] = (self.vec(a[2]) << self.get(a[1]))[on]
        elif op == 'v_lshl_or_b32':
            self.vec(a[0])[on] = (self.vec(a[1]) << self.get(a[2]) | self.vec(a[3]))[on]
        elif op in ('v_mbcnt_lo_u32_b32', 'v_mbcnt_hi_u32_b32'):
            lane = np.arange(64)
            x = np.minimum(lane, 32) if '_lo_' in op else np.maximum(lane, 32) - 32
            assert self.get(a[1]) == 0xffffffff
            self.vec(a[0])[on] = (x + self.vec(a[2])).astype(np.uint32)[on]
        elif op in ('v_cmp_eq_u32', 'v_cmp_ne_u32'):
            x = self.vec(a[1]) == self.vec(a[2])
            self.put('vcc', bits((x if '_eq_' in op else ~x) & on), True)
        elif op == 'v_addc_co_u32':
            c = self.get('vcc', True)
            x = self.vec(a[2]).astype(np.uint64) + self.vec(a[3]) + np.array([c >> i & 1 for i in range(64)], np.uint64)
            self.vec(a[0])[on] = (x & 0xffffffff).astype(np.uint32)[on]
            self.put('vcc', bits((x >> 32 != 0) & on), True)
        elif op in ('ds_write_b32', 'ds_read_b32', 'global_load_dword', 'global_store_dword'):
            off = next((int(x[7:]) for x in a if x.startswith('offset:')), 0)
            load = 'load' in op or 'read' in op
            glob = op.startswith('global')
            m = self.u.mem if glob else self.u.lds
            at = self.vec(a[1] if load else a[0])[on].astype(np.int64) + off + (self.get(a[2], True) if glob else 0)
            assert (at % 4 == 0).all()
            if load:
                self.vec(a[0])[on] = m[at // 4]
            else:
                m[at // 4] = self.vec(a[1])[on]
        else:
            raise SystemExit('unknown instruction ' + op)
        self.pc = nxt
        return True


P = programs()
S = dict(groups=2, waves=20, ns=80, nv=4)


def fill(u):
    u.new()
    assert u.run(P['FILL_S'], **S) and u.run(P['FILL_V'])


def left(u):
    """scalar registers, vector registers, shared memory that aren't zero: what the chip's own readers find, and what is really there"""
    s, v, m = u.s.copy(), u.v.copy(), u.lds.copy()
    u.new()
    u.mem[FOUND_S // 4:FOUND_V // 4 + 0x8000] = 0xffffffff
    assert u.run(P['READ_S'], **S)
    fs = u.mem[(FOUND_S + UNIT * 512) // 4:][:64]
    fs = fs[fs != 0xffffffff]
    assert len(fs) == 40, len(fs)
    u.s, u.v, u.lds = s.copy(), v.copy(), m.copy()
    assert u.run(P['READ_V'])
    fv = u.mem[(FOUND_V + UNIT * 1024) // 4:][:256]
    assert (fv != 0xffffffff).all()
    u.s, u.v, u.lds = s, v, m
    found = int(fs.sum()), int((fv & 0xffff).sum()), int((fv >> 16).sum())
    real = int((s != 0).sum()), int((v[:, 1:] != 0).sum()), int((m != 0).sum())
    assert found == real, (found, real)
    return found


FULL = (3200, 4 * 255 * 64, 16384)
bad = 0


def check(name, ok, *what):
    global bad
    bad += not ok
    print('ok     ' if ok else 'FAILED ', name, *what)


rounds = int(sys.argv[1]) if len(sys.argv) > 1 else 6
full, clean, half, loose, one = [], [], [], [], []
for seed in range(rounds):
    u = Unit(seed, [1, .5, .02][seed % 3])
    fill(u)
    full.append(left(u))
    u.new()
    assert u.run(P['WIPE_V'], inputs=True)
    check('the vector wipe names its four SIMDs', (u.mem[(PLACES + UNIT * 512) // 4 + 64:][:64] == u.number).sum() == 4)
    a = left(u)
    check('the vector wipe alone leaves scalar registers', a[0] > 2000 and a[1:] == (0, 0), a)
    u.new()
    ok = u.run(P['WIPE_S'], inputs=True, **S)
    clean.append(left(u) if ok else None)
    check('no vector register is left, v0 included', ok and not u.v.any() and not u.lds.any())
    fill(u)
    u.run(P['WIPE_V'])
    u.run(P['LOOSE_S'], groups=1, waves=20, ns=80, nv=4)
    half.append(left(u)[0])
    fill(u)
    u.run(P['WIPE_V'])
    u.run(P['LOOSE_S'], **S)
    loose.append(left(u)[0])
check('without a wipe the readers find all', set(full) == {FULL}, set(full))
check('the wipe leaves nothing', set(clean) == {(0, 0, 0)}, set(clean))
check('half the waves leave registers', min(half) >= 1600 - 80, half)
check('all waves without the meeting leave registers, when the second group comes late', max(loose) > 0, loose)
u = Unit(1, 1)
check('the wipe until 2026-12-29 (s_barrier for 20 waves) never ends', not u.run(P['OLD_S'], **S))
u = Unit(1, 1)
u.taken.add((2, 7))
u.new()
check('one slot taken by another wave: it does not end', not u.run(P['WIPE_S'], **S))
u = Unit(1, 1)
u.new()
check('one group only: it does not end', not u.run(P['WIPE_S'], groups=1, waves=20, ns=80, nv=4))
print('FAILED' if bad else 'all ok')
sys.exit(bad != 0)
