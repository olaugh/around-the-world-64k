"""Pack the intro: flat image + list of absolute-address places, as one LZMA stream.
usage: pack.py image_at_0.bin image_at_DELTA.bin delta_hex combined.map   (writes payload.lz, payload.inc)"""
import sys, lzma, struct, re
a = bytearray(open(sys.argv[1], 'rb').read()); b = open(sys.argv[2], 'rb').read()
delta = int(sys.argv[3], 16)
n = len(a.rstrip(b'\0'))
n = (n + 3) & ~3
a = a[:n] + bytes(max(0, n - len(a))); b = b[:n] + bytes(max(0, n - len(b)))
fix = []; i = 0
while i < n:
    if i + 4 <= n and (struct.unpack_from('<I', b, i)[0] - struct.unpack_from('<I', a, i)[0]) & 0xffffffff == delta:
        fix.append(i); i += 4
    else:
        if a[i] != b[i]: raise SystemExit('images differ at %#x other than by the base' % i)
        i += 1
# calls: relative -> absolute target, so that repeated calls look alike
i = 0
while i + 5 <= n:
    if a[i] == 0xE8:
        r = struct.unpack_from('<i', a, i + 1)[0]
        if -i <= r < n - i: struct.pack_into('<i', a, i + 1, r + i)
        elif n - i <= r < n: struct.pack_into('<i', a, i + 1, r - n)
        i += 5
    else: i += 1
table = bytearray(); last = -1
for p in fix:
    d = p - last; last = p
    g = [d & 127]; d >>= 7
    while d: g.append((d & 127) | 128); d >>= 7
    table += bytes(reversed(g))
table.append(0)
raw = bytes(a) + bytes(table)
lz = lzma.compress(raw, format=lzma.FORMAT_RAW, filters=[dict(id=lzma.FILTER_LZMA1, preset=9 | lzma.PRESET_EXTREME, lc=0, lp=0, pb=0, dict_size=1 << 20)])
m = open(sys.argv[4]).read()
mem = int(re.search(r'Memory size:\s+([0-9a-f]+)', m).group(1), 16)
st = re.search(r'^STACK\s+STACK\s+\S+\s+([0-9a-f]+)\s+([0-9a-f]+)', m, re.M)
top = int(st.group(1), 16) + int(st.group(2), 16)
mem = (max(mem, top, len(raw)) + 0xfff) & ~0xfff
open('payload.lz', 'wb').write(lz)
open('payload.inc', 'w').write('%%define IMAGE %d\n%%define TOTAL %d\n%%define MEMORY %d\n%%define STACKTOP %d\n' % (n, len(raw), mem, top))
print('image %d bytes, %d address places (%d bytes of list), packed %d' % (n, len(fix), len(table), len(lz)))
