#!/usr/bin/env python3
# Makes gen8_facts.h from Mesa's src/intel/genxml/gen80.xml (MIT): length of each command and the dwords where a 48-bit address or offset starts.
# parse8_test.cpp compares the checker's own tables with it. use: gen8_facts.py gen80.xml > gen8_facts.h
# Commands that a generation doesn't describe itself are those of the one it imports. SPDX-License-Identifier: MIT
import os, sys, xml.etree.ElementTree as E
def load(path, kind):
    r = E.parse(path).getroot(); all = {}
    for m in r.findall('import'):
        gone = {x.get('name') for x in m.findall('exclude')}
        all.update({k: v for k, v in load(os.path.join(os.path.dirname(path), m.get('name')), kind).items() if k not in gone})
    all.update({x.get('name'): x for x in r.findall(kind)})
    return all
structs = load(sys.argv[1], 'struct')
print('// made by gen8_facts.py from Mesa\'s genxml/gen80.xml (MIT). SPDX-License-Identifier: MIT\nstruct Fact { uint32_t cmd; uint8_t mi, len, at[6]; const char *name; };       // len 0: any\nstatic const Fact kFacts[] = {')
for i in sorted(load(sys.argv[1], 'instruction').values(), key=lambda x: x.get('name')):
    f = {x.get('name'): int(x.get('default')) for x in i.iter('field') if x.get('default') is not None}
    if i.get('engine') and 'render' not in i.get('engine'): continue
    if f.get('Command Type') == 0: cmd, mi = f['MI Command Opcode'], 1
    elif f.get('Command Type') == 3:
        a = f.get('Command SubType', f.get('Pipeline', f.get('Media Command Pipeline', 0))); b = f.get('3D Command Opcode', f.get('Media Command Opcode', 0)); c = f.get('3D Command Sub Opcode', f.get('SubOpcode', f.get('Media Command Sub-Opcode', 0)))
        cmd, mi = 3 << 13 | a << 11 | b << 8 | c, 0
    else: continue
    at = []
    def walk(node, base):
        for x in node:
            if x.tag == 'group':
                for k in range(int(x.get('count'))): walk(x, base + int(x.get('start')) + k * int(x.get('size')))
                continue
            if x.tag != 'field': continue
            s, e = base + int(x.get('start')), base + int(x.get('end'))
            if x.get('type') in structs and e - s >= 32: walk(structs[x.get('type')], s)
            elif x.get('type') in ('address', 'offset') and e // 32 > s // 32: at.append(s // 32)
            elif x.get('type') == 'address' and x.get('name').endswith(' High') and s % 32 == 0: at.append(s // 32 - 1)
    walk(i, 0)
    # several fields of a struct may share a dword
    at = sorted(set(at))
    print('\t{0x%x, %d, %s, {%s}, "%s"},' % (cmd, mi, i.get('length') or 0, ', '.join(map(str, at)) or '0', i.get('name')))
print('};')
