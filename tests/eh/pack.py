#!/usr/bin/env python3
"""pack.py <in.dll> <out.dll>: rewrites the exception tables of a test DLL from the plain form (__CxxFrameHandler3) to the packed one (__CxxFrameHandler4).
No compiler on this Mac writes the packed form, so every C++ case of the tests runs a second time this way. The DLL has to import __CxxFrameHandler4 as well (msvc_rt.cpp)."""
import re
import struct
import sys

d = bytearray(open(sys.argv[1], 'rb').read())
u32 = lambda o: struct.unpack_from('<I', d, o)[0]
i32 = lambda o: struct.unpack_from('<i', d, o)[0]
pe = u32(60)
count, = struct.unpack_from('<H', d, pe + 6)
opt = pe + 24
table = opt + struct.unpack_from('<H', d, pe + 20)[0]
sections = [struct.unpack_from('<IIII', d, table + 40 * i + 8) for i in range(count)]


def off(rva):
    for size, at, raw, start in sections:
        if at <= rva < at + max(size, raw):
            return rva - at + start
    raise ValueError(hex(rva))


def slots():
    at = off(u32(opt + 112 + 8))
    while u32(at + 12):
        names, own, i = off(u32(at) or u32(at + 16)), u32(at + 16), 0
        while v := struct.unpack_from('<Q', d, names + 8 * i)[0]:
            if not v >> 63:
                n = off(v & 0x7fffffff) + 2
                yield d[n:d.index(0, n)].decode(), own + 8 * i
            i += 1
        at += 20


slot = dict(slots())
size_of_image, align = u32(opt + 56), u32(opt + 32)
base, blob = size_of_image, bytearray()


def number(v):
    for n in range(1, 5):
        if v < 1 << 7 * n:
            return ((v << n) | ((1 << (n - 1)) - 1)).to_bytes(n, 'little')
    return b'\x0f' + struct.pack('<I', v)


def place(data):
    global blob
    at = base + len(blob)
    blob += data
    return at


def thunk_to(name):
    for size, at, raw, start in sections[:1]:
        for o in range(start, start + min(size, raw) - 6):
            if d[o] == 0xff and d[o + 1] == 0x25 and o - start + at + 6 + i32(o + 2) == slot[name]:
                return o - start + at
    raise SystemExit('no way to ' + name)


plain, packed = thunk_to('__CxxFrameHandler3'), thunk_to('__CxxFrameHandler4')
rows = [struct.unpack_from('<III', d, off(u32(opt + 112 + 24)) + 12 * i) for i in range(u32(opt + 112 + 28) // 12)]


def read(f):
    f = off(f)
    states, unwinds, tries, try_map, ips, ip_map = (u32(f + 4 * i) for i in range(1, 7))
    unwind = [(i32(off(unwinds) + 8 * i), u32(off(unwinds) + 8 * i + 4)) for i in range(states)]
    tried = []
    for i in range(tries):
        t = off(try_map) + 20 * i
        c = off(u32(t + 16))
        tried.append((i32(t), i32(t + 4), i32(t + 8), [struct.unpack_from('<IIiII', d, c + 20 * k) for k in range(u32(t + 12))]))
    return unwind, tried, [(u32(off(ip_map) + 8 * i), i32(off(ip_map) + 8 * i + 4)) for i in range(ips)], u32(f + 36)


ends = {b: e for b, e, _ in rows}


def ways_out(handler, parent):
    """The packed form may hold the places a catch block goes on at; the block then answers with a number. Where its code loads such places it is changed to do that."""
    found, o = [], off(handler)
    for o in range(off(handler), off(ends[handler]) - 6):
        if d[o:o + 3] == b'\x48\x8d\x05' and parent <= (to := o - off(handler) + handler + 7 + i32(o + 3)) < ends[parent]:  # lea rax, [place]
            found.append((o, to))
    if not 0 < len(found) <= 2:
        return []
    for i, (o, _) in enumerate(found):
        d[o:o + 7] = b'\xb8' + struct.pack('<I', i) + b'\x66\x90'  # mov eax, i
    return [to - parent for _, to in found]


def object_of(action):
    """A function that only destroys one object of the frame: which object, and what destroys it."""
    code = bytes(d[off(action):off(ends.get(action, action))])
    m = re.search(rb'\x48\x8d(?:\x6a(.)|\xaa(.{4})).{0,8}?\x48\x8d(?:\x4d(.)|\x8d(.{4}))\xe8(.{4})', code, re.S)  # lea rbp, [rdx+a]; lea rcx, [rbp+b]; call
    if not m or code.count(b'\xe8') != 1:
        return None
    a, b = (struct.unpack('<b' if len(x) == 1 else '<i', x)[0] for x in (m[1] or m[2], m[3] or m[4]))
    return (action + m.end() + struct.unpack('<i', m[5])[0], a + b) if a + b > 0 else None


done = objects = numbered = 0
for begin, end, info in rows:
    u = off(info)
    if d[u] >> 3 & 4 or not d[u] >> 3 & 3:
        continue
    tail = u + 4 + 2 * ((d[u + 2] + 1) & ~1)
    if u32(tail) != plain:
        continue
    unwind, tried, ips, flags = read(u32(tail + 4))
    low, high, frame = 0, len(unwind) - 1, None  # which of the plain table's states are this function's: a catch block counts its own from 0
    for t in tried:
        for c in t[3]:
            if c[3] == begin:
                low, high, frame = t[1] + 1, t[2], c[4]
    mine = lambda s: s - low if low <= s <= high else -1
    head = (0 if frame is None else 1) | (8 if high >= low else 0) | (32 if flags & 1 else 0) | (64 if flags & 4 else 0)
    unwind_at = try_at = 0
    if high >= low:
        out, starts = bytearray(), []
        for to, action in unwind[low:high + 1]:
            starts.append(len(out))
            back = len(out) - starts[mine(to)] if mine(to) >= 0 else len(out) + 1
            alone = object_of(action) if action else None
            objects += alone is not None
            out += number(back << 2 | (1 if alone else 3 if action else 0)) + (struct.pack('<I', alone[0]) + number(alone[1]) if alone else struct.pack('<I', action) if action else b'')
        unwind_at = place(number(high - low + 1) + out)
    inside = [t for t in tried if low <= t[0] and t[2] <= high]
    if inside:
        head |= 16
        lists = []
        for t in inside:
            out = number(len(t[3]))
            for adjectives, kind, thing, handler, _ in t[3]:
                assert thing >= 0
                ways = ways_out(handler, begin)
                numbered += len(ways)
                out += bytes([(1 if adjectives else 0) | (2 if kind else 0) | (4 if thing else 0) | len(ways) << 4]) + (number(adjectives) if adjectives else b'')
                out += (struct.pack('<I', kind) if kind else b'') + (number(thing) if thing else b'') + struct.pack('<I', handler) + b''.join(number(w) for w in ways)
            lists.append(place(out))
        try_at = place(number(len(inside)) + b''.join(number(t[0] - low) + number(t[1] - low) + number(t[2] - low) + struct.pack('<I', at) for t, at in zip(inside, lists)))
    before = [s for ip, s in ips if ip <= begin]
    here = [(begin, before[-1] if before else -1)] + [(ip, s) for ip, s in ips if begin < ip < end]
    out, last = number(len(here)), begin
    for ip, s in here:
        out += number(ip - last) + number(mine(s) + 1)
        last = ip
    ip_at = place(out)
    made = bytes([head]) + (struct.pack('<I', unwind_at) if unwind_at else b'') + (struct.pack('<I', try_at) if try_at else b'') + struct.pack('<I', ip_at) + (number(frame) if frame is not None else b'')
    struct.pack_into('<II', d, tail, packed, place(made))
    done += 1

# one more section at the end holds it all
while len(d) % 512:
    d += b'\0'
struct.pack_into('<8sIIIIIIHHI', d, table + 40 * count, b'.packed', len(blob), base, (len(blob) + 511) & ~511, len(d), 0, 0, 0, 0, 0x40000040)
struct.pack_into('<H', d, pe + 6, count + 1)
struct.pack_into('<I', d, opt + 56, (base + len(blob) + align - 1) & ~(align - 1))
d += blob + bytes(-len(blob) % 512)
open(sys.argv[2], 'wb').write(d)
print(f'{done} functions packed, {len(blob)} bytes; {objects} objects destroyed without a function between, {numbered} ways out of catch blocks by number')
