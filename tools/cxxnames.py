#!/usr/bin/env python3
"""Two steps of port/cxx/build.sh.
  cxxnames.py names <directives of the objects> <out.s>   the names under which the library serves its functions, as a table for the linker. The names are long (100 KB of
      text), so a hash of 4 bytes stands for each, and the place behind it. port/pe/cxx.cpp looks a mod's imports up by the same hash.
  cxxnames.py lay <in.dll> <out.bin> <out.S>              the library as it lies in memory once it is loaded, and where that table is."""
import re
import struct
import sys


def fnv(name):
    h = 2166136261
    for c in name.encode():
        h = (h ^ c) * 16777619 & 0xffffffff
    return h


def as_short(name):
    """The name of the same function for unsigned short, which is what wchar_t is in mods built with /Zc:wchar_t-."""
    if not name.startswith('?') or '_Winit' in name or not re.search(r'[@VABEPQ]_W|\?\$\w+@_W', name):
        return None
    if name.startswith('??$_Getvals@_W@'):  # a helper that takes a wchar_t whatever its class is made for
        return name.replace('time_get@_W', 'time_get@G').replace('iterator@_WU?$char_traits@_W@', 'iterator@GU?$char_traits@G@')
    # In a name an earlier parameter comes again as a number, but only if its type has more than one letter: G has one, _W has two. It matters in one function.
    return re.sub(r'(GPEBUtm@@PEBG)4@Z$', r'\g<1>3@Z', name.replace('_WU?$char_traits@_W@', 'GU?$char_traits@G@').replace('_W', 'G'))


def names(directives, out):
    served = {}
    for word in re.findall(r'/EXPORT:("[^"]+"|\S+)', open(directives, encoding='utf-8', errors='replace').read(), re.I):
        name = word.strip('"').split(',')[0]
        served[name] = name
    for name in sorted(served):
        twin = as_short(name)
        if twin:
            served.setdefault(twin, name)
    rows = sorted((fnv(n), n, target) for n, target in served.items())
    for a, b in zip(rows, rows[1:]):
        if a[0] == b[0]:
            sys.exit(f'cxxnames: {a[1]} and {b[1]} have the same hash')
    with open(out, 'w') as f:
        f.write('    .section .rdata,"dr"\n    .p2align 3\n    .globl names\nnames:\n    .long %d\n' % len(rows))
        for h, _, target in rows:
            f.write('    .long %#x, "%s"@IMGREL\n' % (h, target))


def lay(dll, out, source):
    d = open(dll, 'rb').read()
    pe, = struct.unpack_from('<I', d, 0x3c)
    count, = struct.unpack_from('<H', d, pe + 6)
    opt, = struct.unpack_from('<H', d, pe + 20)
    size, head = struct.unpack_from('<II', d, pe + 24 + 56)
    image = bytearray(size)
    image[:head] = d[:head]
    for i in range(count):
        room, at, raw, start = struct.unpack_from('<IIII', d, pe + 24 + opt + 40 * i + 8)
        n = min(raw, room)
        image[at:at + n] = d[start:start + n]
    exports, = struct.unpack_from('<I', image, pe + 24 + 112)  # one: the table of names
    first, = struct.unpack_from('<I', image, exports + 28)
    table, = struct.unpack_from('<I', image, first)
    open(out, 'wb').write(image)
    with open(source, 'w') as f:
        f.write('    .section .data.cxx,"aw",@progbits\n    .balign 16\n    .globl vp_cxx, vp_cxx_end, vp_cxx_names\n    .hidden vp_cxx, vp_cxx_end, vp_cxx_names\n'
                f'vp_cxx:\n    .incbin "{out}"\nvp_cxx_end:\n    .set vp_cxx_names, vp_cxx + {table}\n')
    print(f'the C++ library: {size} bytes')


if __name__ == '__main__':
    {'names': names, 'lay': lay}[sys.argv[1]](*sys.argv[2:])
