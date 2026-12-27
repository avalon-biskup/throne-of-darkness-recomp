"""SPR8 pictures (.s8) of the LOT archives, with the fingerprints runtime/sps.c gives them."""
import struct, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lot import Lot
import numpy as np
M = (1 << 64) - 1; K = 0x9E3779B97F4A7C15
def mix(h, b):
    n = len(b)//8
    for v in struct.unpack_from(f'<{n}Q', b): h = ((h ^ v)*K) & M; h ^= h >> 29
    r = b[n*8:]
    if r: h = ((h ^ int.from_bytes(r, 'little') ^ (len(r) << 56))*K) & M; h ^= h >> 32
    return h
def own_palette(b):
    p, t = struct.unpack_from('<2I', b, 0x20); q = struct.unpack_from('<I', b, p)[0] if p+4 <= len(b) else 0
    return b[q:q+512] if p < q <= p+16 and q+512 <= len(b) and b[q:q+2] == b'\x1f\xf8' else None
def key(data, pal): return mix(data, pal[2:])
def frames(b):
    """(top, left, w, h, index picture, opacity 0..255, fingerprint of the data) of each frame"""
    p, t = struct.unpack_from('<2I', b, 0x20); first = struct.unpack_from('<I', b, t)[0]; n = (min(first, p if p > t else first) - t)//4; out = []
    for k in range(n):
        f = struct.unpack_from('<I', b, t+4*k)[0]
        if f + 0x11 >= len(b): continue
        top, bot, left, right = struct.unpack_from('<4H', b, f+4); w, h = right-left, bot-top
        if w <= 0 or h <= 0 or w > 2048 or h > 2048 or b[f+0x10]: continue
        ix = np.zeros((h, w), 'u1'); al = np.zeros((h, w), 'u1'); q = f+0x11; y = x = 0
        try:
            while y < h:
                o = b[q]; q += 1; n_ = o >> 2
                if o & 3 == 3: n_ += 1; ix[y, x:x+n_] = np.frombuffer(b, 'u1', n_, q); al[y, x:x+n_] = 255; q += n_; x += n_
                elif o & 1:
                    if x < w: ix[y, x] = b[q]; al[y, x] = 255*(32-min(n_, 32))//32
                    q += 1; x += 1
                elif o & 2: y += 1; x = n_
                else: x += n_
        except (IndexError, ValueError): continue
        out.append((top, left, w, h, ix, al, mix(1, b[f+4:q])))
    return out
def colours(pal):
    v = np.frombuffer(pal, '<u2').astype(int); r, g, b = v >> 11, v >> 5 & 63, v & 31
    return np.stack([r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2], 1).astype('u1')
def pictures(path, want=lambda p: True, more=()):
    """(name, frame number, frame, palette) of every picture; a file without colours uses the PAL_ file next to or above it, there or in the archives of more"""
    L = Lot(path); allf = [(p, f) for p, f in L.walk() if p.lower().endswith('.s8')]; pals = {}
    for X in (L, *map(Lot, more)):
        for p, f in X.walk():
            d, n = os.path.split(p)
            if n.lower().endswith('.s8') and (n.lower().startswith('pal_') or f[1] in (578, 580)):
                q = own_palette(X.read(f))
                if q: pals.setdefault(d.lower(), []).append((n, q))
    for p, f in allf:
        if not want(p) or os.path.basename(p).lower().startswith('pal_'): continue
        b = L.read(f); q = own_palette(b); ps = [q] if q else []; d = os.path.dirname(p).lower()
        while not ps:
            ps = [x for _, x in pals.get(d, [])]
            if not d: break
            d = os.path.dirname(d)
        for k, fr in enumerate(frames(b)): yield p, k, fr, ps
