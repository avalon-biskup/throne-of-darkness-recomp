"""Redraws pictures of a LOT archive 4x larger with Real-ESRGAN and packs them for the renderer.
usage: art.py MODEL.pth OUT.pak FILE.lot PATTERN [FILE.lot PATTERN ...]      (or OUT = a folder: before/after pictures)
PALETTES: other archives to look for colours in.
Pack: "TODA" u32 count, then count x {u64 fingerprint, u32 offset, u32 size, u16 w, u16 h, u32 0}, then PNG files."""
import sys, os, io, re, struct, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np, torch
from PIL import Image
from spandrel import ModelLoader
import s8
GRAIN = float(os.environ.get('GRAIN', .2))       # how much of the original's own texture stays
FRAMES = int(os.environ.get('FRAMES', 1 << 30))   # only so many of each file (256: a Korean font's Western letters)
dev = 'mps' if torch.backends.mps.is_available() else 'cpu'
net = ModelLoader(device=dev).load_from_file(sys.argv[1]).eval()
def run(a):
    """a: h x w x 3 floats 0..1, returns 4x"""
    h, w = a.shape[:2]; T = 384; P = 16; out = np.zeros((h*4, w*4, 3), 'f4')
    a = np.pad(a, ((P, P), (P, P), (0, 0)), 'reflect' if min(h, w) > P else 'edge')
    for y in range(0, h, T):
        for x in range(0, w, T):
            hh, ww = min(T, h-y), min(T, w-x); t = a[y:y+hh+2*P, x:x+ww+2*P]
            # whole multiples of 32 keep the graphics chip from preparing itself for every size anew
            H, W = -(-t.shape[0]//32)*32, -(-t.shape[1]//32)*32; t = np.pad(t, ((0, H-t.shape[0]), (0, W-t.shape[1]), (0, 0)), 'edge')
            with torch.inference_mode(): o = net(torch.from_numpy(t.transpose(2, 0, 1)[None].copy()).to(dev))[0].float().cpu().numpy().transpose(1, 2, 0)
            out[y*4:(y+hh)*4, x*4:(x+ww)*4] = o[P*4:(P+hh)*4, P*4:(P+ww)*4]
    return out.clip(0, 1)
def spread(rgb, a):
    """colours of see-through pixels taken from their neighbours, so outlines don't pick up black"""
    c = rgb*(a[..., None] > 0); w = (a > 0).astype('f4')
    for _ in range(12):
        if w.min() > 0: break
        cs = np.pad(c, ((1, 1), (1, 1), (0, 0))); ws = np.pad(w, 1); C = sum(cs[1+dy:1+dy+c.shape[0], 1+dx:1+dx+c.shape[1]] for dy in (-1, 0, 1) for dx in (-1, 0, 1)); W = sum(ws[1+dy:1+dy+w.shape[0], 1+dx:1+dx+w.shape[1]] for dy in (-1, 0, 1) for dx in (-1, 0, 1))
        n = (w == 0) & (W > 0); c[n] = C[n]/W[n][:, None]; w[n] = 1
    return c
def redraw(ix, al, pal):
    rgb = s8.colours(pal)[ix].astype('f4')/255; a = al.astype('f4')/255; soft = (al > 0) & (al < 255)
    straight = np.where(soft[..., None], np.minimum(rgb/np.maximum(a, .1)[..., None], 1), rgb)        # half see-through colours are stored darkened
    big = run(spread(straight, a)); H, W = big.shape[:2]
    lo = np.asarray(Image.fromarray((np.clip(spread(straight, a), 0, 1)*255).astype('u1')).resize((W, H), Image.BICUBIC)).astype('f4')/255
    f = lambda v: np.stack([np.asarray(Image.fromarray(v[..., k]).resize((W//4//4+1, H//4//4+1), Image.BOX).resize((W, H), Image.BICUBIC)) for k in range(3)], 2)
    big = np.clip(big + (f(lo) - f(big)) + GRAIN*(lo - big), 0, 1)                                                      # keep the original's overall colours
    if al.min() == 255: A = np.ones((H, W), 'f4')
    else:
        A = run(np.repeat(np.pad(a, 4)[..., None], 3, 2))[16:-16, 16:-16].mean(2)
        if not soft.any(): A = np.clip((A - .5)*2.5 + .5, 0, 1)
        A[A < .02] = 0; A[A > .98] = 1
    return (np.concatenate([big*A[..., None], A[..., None]], 2)*255 + .5).astype('u1')                # colour times opacity
if __name__ == '__main__':
    out = sys.argv[2]; pack = out.endswith('.pak'); items = {}; t0 = time.time()
    for lot, pre in zip(sys.argv[3::2], sys.argv[4::2]):
        for p, k, fr, pals in s8.pictures(lot, lambda p: re.match(pre, p, re.I), os.environ.get('PALETTES', '').split()):
            if k >= FRAMES: continue
            for pal in pals:
                key = s8.key(fr[6], pal)
                if key not in items: items[key] = (p, k, fr, pal)
    print(len(items), 'pictures', flush=True); done = []; os.makedirs(out if not pack else os.path.dirname(out) or '.', exist_ok=True)
    for n, (key, (p, k, fr, pal)) in enumerate(sorted(items.items(), key=lambda i: (i[1][2][3], i[1][2][2]))):
        q = redraw(fr[4], fr[5], pal)
        if pack: b = io.BytesIO(); Image.fromarray(q, 'RGBA').save(b, 'PNG', compress_level=6); done.append((key, b.getvalue(), q.shape[1], q.shape[0]))
        else:
            o = np.concatenate([s8.colours(pal)[fr[4]]*(fr[5][..., None] > 0), fr[5][..., None]], 2).astype('u1'); o = o.repeat(4, 0).repeat(4, 1); Image.fromarray(np.concatenate([o, q], 1)[..., :3]).save(os.path.join(out, p.replace('/', '_')[:-3]+f'-{k}.png'))
        if n % 250 == 249: print(n+1, f'{time.time()-t0:.0f} s', flush=True)
    if pack:
        done.sort(); at = 8 + 24*len(done)
        with open(out, 'wb') as f:
            f.write(b'TODA'+struct.pack('<I', len(done)))
            for key, b, w, h in done: f.write(struct.pack('<QIIHHI', key, at, len(b), w, h, 0)); at += len(b)
            for d in done: f.write(d[1])
        print(out, at, 'bytes')
    print(f'{time.time()-t0:.0f} s')
