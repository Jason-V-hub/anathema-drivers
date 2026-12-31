#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Mistakes put into btname.h and btid.h one by one; test_name.c or test_id.c has to notice each by a failed check"""
import os, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
M = [
    ('btname.h', 'return lent && own && !strcmp(own, BTNAME_SHOWN);', 'return false;'),
    ('btname.h', 'return lent && own && ', 'return own && '),
    ('btname.h', 'own && !strcmp(own, BTNAME_SHOWN)', 'own'),
    ('btname.h', '"Bluetooth USB Adapter"', '"Bluetooth USB Host Controller"'),
    ('btid.h', '|| vendor == 0x0a5c;', '|| vendor == 0x0a5c || vendor == 0x05ac;'),
    ('btid.h', ' && v != 0x05ac', ''),
]
missed = 0
for name, a, b in M:
    with tempfile.TemporaryDirectory() as t:
        os.mkdir(t + '/test')
        for f in 'btname.h', 'btid.h':
            shutil.copy(os.path.join(HERE, '..', f), t)
        s = open(f'{t}/{name}').read()
        assert s.count(a) == 1, (name, a)
        open(f'{t}/{name}', 'w').write(s.replace(a, b))
        x = 'test_name.c' if name == 'btname.h' else 'test_id.c'
        shutil.copy(os.path.join(HERE, x), t + '/test')
        subprocess.run([os.environ.get('CC', 'gcc'), '-w', '-o', t + '/x', f'{t}/test/{x}'], check=True)
        r = subprocess.run([t + '/x'], capture_output=True, text=True)
        if r.returncode != 1 or 'BAD' not in r.stdout:
            missed += 1
            print('NOT NOTICED', name, a, '->', b)
print(f'{len(M) - missed} of {len(M)} mistakes noticed')
sys.exit(missed != 0)
