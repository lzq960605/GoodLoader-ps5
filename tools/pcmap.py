#!/usr/bin/env python3
"""Pack the text tables used by GoodLoader.

    pcmap.py --pack <pc_rows.tsv> <output.bin>
    pcmap.py <functions.tsv>

The second form refreshes the tables from an external function list and
the reviewed entries in game/common/pc_rows.txt. The checked-in tables
are sufficient for the first form.
"""
import csv, os, struct, sys
from collections import Counter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BLOCK = 64
LOOKED, SURE, OFF = 1, 2, 3
# why a row is not used; the texts are in port/pe/pc_rows.cpp
DOUBT, KINDS, LOCK, FREE, DELETE, VERSION, HAND = 1, 2, 3, 4, 5, 6, 7
LEVELS = {'1': 1, '2': 2, '3': 3, '4': 4, '5': 5, 'table': 6}
SURE_LEVELS, SURE_KINDS = ('1', '2', '3', 'table'), ('plain', 'plain with floats', 'values')
PLAIN = str.maketrans('Pv', 'if')  # a pointer goes the way of a whole number


def varint(n):
    out = bytearray()
    while n > 127:
        out.append(n & 127 | 128)
        n >>= 7
    return bytes(out + bytes([n]))


def zigzag(n):
    return n << 1 if n >= 0 else (-n << 1) - 1


def looked_at(path):
    """offset -> (on, kinds or '')"""
    rows = {}
    for number, line in enumerate(open(path, encoding='utf-8'), 1):
        words = line.split('#')[0].split()
        if not words:
            continue
        if len(words) not in (2, 3) or words[1] not in ('on', 'off') or int(words[0], 16) in rows or set(''.join(words[2:])) - set('ikbcwsfHV0X'):
            sys.exit(f'{path}:{number}: "offset on|off [kinds]"')
        rows[int(words[0], 16)] = (words[1] == 'on', words[2] if len(words) == 3 else '')
    return rows


def judge(row, to, seen):
    """(state, why, kinds) of one row"""
    kinds = '' if '|' in row['kinds'] else row['kinds'].translate(PLAIN)
    if not to:
        return OFF, VERSION, ''
    if seen:
        return (LOOKED, 0, seen[1] or kinds) if seen[0] else (OFF, HAND, '')
    if row['doubt'] or row['level'] not in SURE_LEVELS:
        return OFF, DOUBT, ''
    if row['arguments'] not in SURE_KINDS or '0' in kinds:
        return OFF, KINDS, ''
    for word, why in (('delete', DELETE), ('free', FREE), ('lock', LOCK)):
        if word in row['care']:
            return OFF, why, ''
    return SURE, 0, kinds


def pack(rows):
    """Blocks of rows, each found by its first offset. A row: state | level << 2 | why << 5, the way from the offset before it, and when it is used the way from the function before it (in 16 bytes) and its kinds."""
    words = {k: i for i, (k, _) in enumerate(Counter(r[3] for r in rows if r[1] != OFF).most_common())}
    if len(words) > 0xffff or max(map(len, words)) > 14:
        sys.exit('more kinds of arguments than the format holds')
    index, body = b'', bytearray()
    for at in range(0, len(rows), BLOCK):
        index += struct.pack('<II', rows[at][0], len(body))
        last, before = rows[at][0], 0
        for rva, state, level, kinds, why, to in rows[at:at + BLOCK]:
            body += bytes([state | level << 2 | why << 5]) + varint(rva - last)
            last = rva
            if state != OFF:
                if to % 16:
                    sys.exit(f'{to:#x} does not begin on 16 bytes')
                body += varint(zigzag(to // 16 - before)) + varint(words[kinds])
                before = to // 16
    names = b''.join(k.encode().ljust(16, b'\0') for k in words)
    head = struct.calcsize('<4s5I')
    return struct.pack('<4s5I', b'PCR1', len(rows), len(index) // 8, len(words), head + len(index) + len(names), len(body)) + index + names + bytes(body)


FIELDS = ['pc_rva', 'state', 'level', 'reason', 'ps5_address', 'kinds']


def read_rows(path):
    with open(path, encoding='ascii', newline='') as source:
        table = csv.reader(source, delimiter='\t')
        if next(table, None) != FIELDS:
            raise ValueError(f'{path} has an unexpected header')
        return [(int(pc, 16), int(state), int(level), '' if kinds == '-' else kinds,
                 int(reason), int(target, 16))
                for pc, state, level, reason, target, kinds in table]


def write_rows(path, rows):
    with open(path, 'w', encoding='ascii', newline='') as output:
        table = csv.writer(output, delimiter='\t', lineterminator='\n')
        table.writerow(FIELDS)
        for pc, state, level, kinds, reason, target in rows:
            table.writerow([hex(pc), state, level, reason,
                            hex(0 if state == OFF else target), kinds or '-'])


def main():
    if len(sys.argv) == 4 and sys.argv[1] == '--pack':
        data = pack(read_rows(sys.argv[2]))
        with open(sys.argv[3], 'wb') as output:
            output.write(data)
        return
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    table = [r for r in csv.DictReader(open(sys.argv[1]), delimiter='\t') if r['level'] != 'native']  # natives are known by their id
    seen = looked_at(f'{ROOT}/game/common/pc_rows.txt')
    left = set(seen) - {int(r['pc_rva'], 16) for r in table}
    if left:
        sys.exit('not in the table: ' + ' '.join(map(hex, sorted(left))))
    for version in ('01.002.001', '01.003.001'):
        rows = []
        for r in table:
            rva, to = int(r['pc_rva'], 16), int(r['ps5_' + version.replace('.', '')] or '0', 16)
            state, why, kinds = judge(r, to, seen.get(rva))
            rows.append((rva, state, LEVELS[r['level']], kinds, why, to))
        rows.sort()
        data = pack(rows)
        write_rows(f'{ROOT}/game/{version}/pc_rows.tsv', rows)
        states = Counter(r[1] for r in rows)
        print(f'{version}: {len(rows)} rows, {states[LOOKED]} looked at, {states[SURE]} sure, {states[OFF]} not used; {len(data) >> 10} KB')


if __name__ == '__main__':
    main()
