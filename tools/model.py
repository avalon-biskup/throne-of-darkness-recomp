"""Real-ESRGAN's x4plus network as runtime/art.c wants it: halves, in the order shaders/conv.comp reads them.
usage: model.py RealESRGAN_x4plus.pth model.bin"""
import sys, numpy as np, torch
d = torch.load(sys.argv[1], weights_only=True, map_location='cpu'); d = d.get('params_ema', d); out = []; at = 0; head = []
names = ['conv_first'] + [f'body.{b}.rdb{r}.conv{c}' for b in range(23) for r in (1, 2, 3) for c in range(1, 6)] + ['conv_body', 'conv_up1', 'conv_up2', 'conv_hr', 'conv_last']
for n in names:
    w, b = d[n+'.weight'].numpy(), d[n+'.bias'].numpy(); O, I = w.shape[:2]; o4, i4 = -(-O//16)*16, -(-I//4)*4
    q = np.zeros((o4, i4, 3, 3), 'f4'); q[:O, :I] = w; e = np.zeros(o4, 'f4'); e[:O] = b
    q = q.reshape(o4//16, 4, 4, i4//4, 4, 9).transpose(0, 3, 5, 1, 4, 2)          # slab, planes in, place, plane out, channel in, channel out
    out += [q.astype('<f2').tobytes(), e.astype('<f4').tobytes()]
open(sys.argv[2], 'wb').write(b''.join(out)); print(len(names), 'convolutions', sum(map(len, out)), 'bytes')
