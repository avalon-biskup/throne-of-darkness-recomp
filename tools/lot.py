"""Throne of Darkness LOT archives: the files' data, a directory, and the directory's size.
The directory is a stream of blocks: u8 type, u16 size - 1, u16 stored size - 1, data; a 0 byte ends it.  Type 1 is plain, 4 is LZO1X; + 0x80: sizes in one byte.
Release 1.2.18 packs files the same way (a file whose flags have bit 0 is plain) and may encrypt an archive: the directory then starts with 1, the magic, 1 and the key.
usage: lot.py list FILE.lot | extract FILE.lot OUTDIR [prefix] | merge IN.lot FOLDER OUT.lot
merge replaces files by the ones with the same path under FOLDER (names compared without case)."""
import struct, sys, os, ctypes, ctypes.util
MAGIC = 0xbeefface
STEP = 0x29384175
def lzo(b, n):
    global _av
    try: _av
    except NameError: _av = ctypes.CDLL(ctypes.util.find_library('avutil') or '/opt/homebrew/lib/libavutil.dylib')
    o = ctypes.create_string_buffer(n+16); i = ctypes.create_string_buffer(b, len(b)+16); ol, il = ctypes.c_int(n), ctypes.c_int(len(b))
    e = _av.av_lzo1x_decode(o, ctypes.byref(ol), i, ctypes.byref(il)); assert not e & ~4 and ol.value == 0, f'bad LZO data ({e}, {ol.value} missing)'     # 4: bytes left over
    return o.raw[:n]
class Stream:
    """reads blocks from b; key: None, or where the cipher stands"""
    def __init__(s, b, p=0, key=None): s.b = b; s.p = p; s.key = key; s.out = b''
    def crypt(s, d):
        if s.key is None: return d
        n = -(-len(d)//4); v = struct.unpack(f'<{n}I', d+bytes(4*n-len(d))); r = struct.pack(f'<{n}I', *(x ^ (s.key+k*STEP & 0xffffffff) for k, x in enumerate(v)))
        s.key = s.key+n*STEP & 0xffffffff; return r[:len(d)]
    def block(s):
        t = s.b[s.p] ^ (0 if s.key is None else s.key & 255); s.p += 1
        if not t: return False
        f = '<BB' if t & 0x80 else '<HH'; z = struct.calcsize(f); n, c = struct.unpack(f, s.crypt(s.b[s.p:s.p+z])); s.p += z; n += 1; c += 1; t &= 0x7f
        assert t in (1, 4), f'block type {t}'; d = s.crypt(s.b[s.p:s.p+(n if t == 1 else c)]); s.p += len(d); s.out += d if t == 1 else lzo(d, n); return True
    def read(s, n):
        while len(s.out) < n: assert s.block(), 'data ends early'
        r, s.out = s.out[:n], s.out[n:]; return r
class Dir:
    def __init__(s, name=''): s.name = name; s.files = []; s.dirs = []
class Lot:
    def __init__(s, path):
        s.f = open(path, 'rb'); end = s.f.seek(-4, 2); n = struct.unpack('<I', s.f.read(4))[0]
        s.f.seek(end-n); s.data_end = end-n; b = s.f.read(n); st = Stream(b); s.key = None; s.v1 = False; v, = struct.unpack('<I', st.read(4))
        if v == 1:
            s.v1 = True; m, fl = struct.unpack('<2I', st.read(8)); assert m == MAGIC
            if fl & 1: s.key = struct.unpack('<I', st.read(4))[0] ^ (end-n)**2*13 & 0xffffffff; assert not st.out and b[st.p] == 0; st = Stream(b, st.p+1, s.key)
        else: assert v == MAGIC, f'{path}: no directory'
        while st.block(): pass
        s.b = b'\0'*4+st.out
        s.p = 4; s.root = Dir(); s.body(s.root); assert s.p == len(s.b)
    def u32(s): v = struct.unpack_from('<I', s.b, s.p)[0]; s.p += 4; return v
    def name(s): n = s.b[s.p]; v = s.b[s.p+1:s.p+1+n]; s.p += 1+n; return v.decode('latin1' if not s.v1 else 'utf-16-le')
    def body(s, d):
        for _ in range(s.u32()):
            nm = s.name(); q = [s.u32() for _ in range(4)]; d.files.append([nm, *(q if not s.v1 else q[1:]+q[:1])])       # name, size, place, flags, 0
        for _ in range(s.u32()):
            x = Dir(s.name()); s.body(x); d.dirs.append(x)
    def walk(s, d=None, pre=''):
        d = d or s.root
        for f in d.files: yield pre+f[0], f
        for x in d.dirs: yield from s.walk(x, pre+x.name+'/')
    def read(s, f):
        s.f.seek(f[2])
        if f[3] & 1: return s.f.read(f[1])
        return Stream(s.f.read(f[1]*2+4096), 0, s.key).read(f[1])
def merge(src, folder, out):
    L = Lot(src); disk = {}; used = 0
    for r, _, fs in os.walk(folder):
        for n in fs:
            if n != '.DS_Store': p = os.path.join(r, n); disk[os.path.relpath(p, folder).lower()] = p
    with open(out, 'wb') as o:
        def body(d, pre):
            nonlocal used
            t = struct.pack('<I', len(d.files))
            for f in d.files:
                p = disk.pop((pre+f[0]).lower(), None); data = open(p, 'rb').read() if p else L.read(f); used += bool(p)
                at = o.tell(); o.write(data); nm = f[0].encode('latin1')
                t += bytes([len(nm)])+nm+struct.pack('<4I', len(data), at, f[3], f[4])
            t += struct.pack('<I', len(d.dirs))
            for x in d.dirs: nm = x.name.encode('latin1'); t += bytes([len(nm)])+nm+body(x, pre+x.name+'/')
            return t
        t = struct.pack('<I', MAGIC)+body(L.root, ''); b = b''
        for k in range(0, len(t), 65536): c = t[k:k+65536]; b += struct.pack('<BHH', 1, len(c)-1, len(c)-1)+c
        b += b'\0'; o.write(b+struct.pack('<I', len(b)))
    return used, sorted(disk)
if __name__ == '__main__':
    cmd, path = sys.argv[1:3]
    if cmd == 'merge':
        n, left = merge(path, sys.argv[3], sys.argv[4]); print(f'{n} files replaced, {len(left)} not in the archive'); print('\n'.join(left[:40]))
    else:
        L = Lot(path)
        for p, f in L.walk():
            if cmd == 'list': print(f'{f[1]:10} {f[2]:10} {f[3]} {f[4]} {p}')
            elif len(sys.argv) < 5 or p.lower().startswith(sys.argv[4].lower()):
                q = os.path.join(sys.argv[3], *p.split('/')); os.makedirs(os.path.dirname(q), exist_ok=True); open(q, 'wb').write(L.read(f))
