"""Joins packs made by art.py.  usage: packs.py OUT.pak IN.pak ...   (the first pack holding a picture wins)"""
import sys, struct
def load(p):
    b = open(p, 'rb').read(); assert b[:4] == b'TODA'; n = struct.unpack_from('<I', b, 4)[0]
    return {k: (b[at:at+sz], w, h) for k, at, sz, w, h, _ in struct.iter_unpack('<QIIHHI', b[8:8+24*n])}
if __name__ == '__main__':
    all_ = {}
    for p in sys.argv[2:]:
        q = load(p); new = {k: v for k, v in q.items() if k not in all_}; all_ |= new; print(p, len(q), 'pictures,', len(new), 'new')
    at = 8 + 24*len(all_)
    with open(sys.argv[1], 'wb') as f:
        f.write(b'TODA'+struct.pack('<I', len(all_)))
        for k, (b, w, h) in sorted(all_.items()): f.write(struct.pack('<QIIHHI', k, at, len(b), w, h, 0)); at += len(b)
        for _, (b, _, _) in sorted(all_.items()): f.write(b)
    print(sys.argv[1], len(all_), 'pictures', at, 'bytes')
