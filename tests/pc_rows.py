#!/usr/bin/env python3
"""For tests/pc_rows.cpp: test a small synthetic table and both game profiles. Set PC_ROWS to also check an external function list. Usage: tests/pc_rows.py <folder for the results>"""
import csv, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, ROOT + '/tools')
import pcmap

out = sys.argv[1]


def put(name, rows, data):
    open(f'{out}/{name}.bin', 'wb').write(data)
    open(f'{out}/{name}.txt', 'w').write(''.join(f'{rva:x} {state} {level} {why} {to if state != pcmap.OFF else 0:x} -{kinds}\n' for rva, state, level, kinds, why, to in rows))


small = [(0x1000, 1, 4, 'if', 0, 0x5000000), (0x1010, 2, 1, 'iHb', 0, 0x401230), (0x1020, 3, 2, '', pcmap.LOCK, 0), (0x1021, 3, 5, '', pcmap.DOUBT, 0), (0x5000, 2, 6, '', 0, 0x401230), (0x6000, 1, 1, 'H', 0, 0x401230), (0x7000, 1, 1, 'iik', 0, 0x401230)]
small += [(0x10000 + 0x130 * i, 2 if i % 3 else 3, 1 + i % 6, 'i' * (i % 12) if i % 3 else '', 0 if i % 3 else pcmap.FREE, 0x400000 + 16 * (i * 7919 % 500000)) for i in range(200)]
put('small', small, pcmap.pack(small))
for version in ('01.002.001', '01.003.001'):
    rows = pcmap.read_rows(f'{ROOT}/game/{version}/pc_rows.tsv')
    put(version, rows, pcmap.pack(rows))

if os.environ.get('PC_ROWS'):
    table = [r for r in csv.DictReader(open(os.environ['PC_ROWS']), delimiter='\t') if r['level'] != 'native']
    seen = pcmap.looked_at(f'{ROOT}/game/common/pc_rows.txt')
    for version in ('01.002.001', '01.003.001'):
        rows = []
        for r in table:
            rva, to = int(r['pc_rva'], 16), int(r['ps5_' + version.replace('.', '')] or '0', 16)
            state, why, kinds = pcmap.judge(r, to, seen.get(rva))
            rows.append((rva, state, pcmap.LEVELS[r['level']], kinds, why, to))
        if pcmap.pack(sorted(rows)) != open(f'{out}/{version}.bin', 'rb').read():
            sys.exit(f'{version} differs from the external function list')
