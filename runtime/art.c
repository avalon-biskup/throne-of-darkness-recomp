/* throne --art GAMEFOLDER OUT.pak MODEL.bin : redraws the interface, icons, faces and letters 4x larger from the player's own game files, with
   Real-ESRGAN's network (tools/model.py) on the graphics card. Prints "progress 0..1 words" lines. OUT.pak appears when all is done; until then
   OUT.pak.part holds what is finished: the next run goes on from there, and the game can already show it (sps.c, art_open).
   Pack: "TODA" ("TODP": unfinished) u32 count, then count x {u64 fingerprint, u32 offset, u32 size, u16 w, u16 h, u32 0}, then QOI files (qoi.h). */
#include "runtime.h"
#include "gpu.h"
#include "qoi.h"
#include <SDL3/SDL.h>
#include <math.h>
#include <stddef.h>
#include <sys/stat.h>
#ifdef _WIN32
#define fseeko fseeko64
#define ftello ftello64
#endif
#define GRAIN .15f                      /* how much of the original's own texture stays */
static u32 g32(const u8 *b, size_t n, size_t p) { u32 v = 0; if (p + 4 <= n) memcpy(&v, b + p, 4); return v; }
static void *must(void *p) { if (!p) { printf("There is not enough memory to draw the art.\n"); exit(1); } return p; }

/* ---- the archives (tools/lot.py): as in 2001, or 1.2.18's own (v1), which may be encrypted */
typedef struct { char path[300]; u32 size, at, flags; } file;
typedef struct { FILE *f; u32 key; file *fs; int n, cap; const u8 *d; size_t dn, p; int bad, v1; } lot;
/* LZO1X */
static int lzo(const u8 *in, size_t n, u8 *out, size_t want) {
    const u8 *e = in + n; u8 *o = out, *oe = out + want; u32 x, cnt, back; int state = 0;
#define NEXT() (in < e ? *in++ : 1u)
#define LEN(mask) do { cnt = x & (mask); if (!cnt) { while (in < e && !(x = *in++)) cnt += 255; cnt += (mask) + x; } } while (0)
#define PLAIN(k) do { u32 k_ = (k); if (k_ > (size_t)(e - in) || k_ > (size_t)(oe - o)) return 0; memcpy(o, in, k_); o += k_; in += k_; } while (0)
    x = NEXT(); if (x > 17) { PLAIN(x - 17); x = NEXT(); if (x < 16) return 0; }
    for (;;) {
        if (x > 15) {
            if (x > 63) { cnt = (x >> 5) - 1; back = (NEXT() << 3) + ((x >> 2) & 7) + 1; }
            else if (x > 31) { LEN(31); x = NEXT(); back = (NEXT() << 6) + (x >> 2) + 1; }
            else { u32 far = (1u << 14) + ((x & 8) << 11); LEN(7); x = NEXT(); back = far + (NEXT() << 6) + (x >> 2); if (back == 1u << 14) return o == oe; }
        } else if (!state) { LEN(15); PLAIN(cnt + 3); x = NEXT(); if (x > 15) continue; cnt = 1; back = (1u << 11) + (NEXT() << 2) + (x >> 2) + 1; }
        else { cnt = 0; back = (NEXT() << 2) + (x >> 2) + 1; }
        cnt += 2; if (back > (size_t)(o - out) || cnt > (size_t)(oe - o)) return 0; for (; cnt; cnt--, o++) *o = o[-(ptrdiff_t)back];
        state = (int)(cnt = x & 3); PLAIN(cnt); x = NEXT(); }
}
static void crypt(u8 *d, size_t n, u32 *key) { if (!*key) return; for (size_t k = 0; k < n; k += 4, *key += 0x29384175) for (size_t j = 0; j < 4 && k + j < n; j++) d[k + j] ^= (u8)(*key >> 8*j); }
/* Reads a stream of blocks from b until want bytes are there (0: until it ends). */
static u8 *blocks(const u8 *b, size_t n, u32 key, size_t want, size_t *got) {
    size_t p = 0, cap = want ? want + 65536 : 1 << 20, o = 0; u8 *out = must(malloc(cap)), *t = must(malloc(65540));
    while (!want || o < want) { if (p >= n) goto no; u32 type = b[p++] ^ (key & 255), z = type & 0x80 ? 2 : 4, plain, packed; if (!type) break; if (p + z > n) goto no; memcpy(t, b + p, z); crypt(t, z, &key); p += z;
        if (z == 2) plain = t[0] + 1u, packed = t[1] + 1u; else plain = (t[0] | (u32)t[1] << 8) + 1, packed = (t[2] | (u32)t[3] << 8) + 1; type &= 0x7f; if (type == 1) packed = plain; else if (type != 4) goto no;
        if (p + packed > n) goto no; memcpy(t, b + p, packed); crypt(t, packed, &key); p += packed; if (o + plain > cap) out = must(realloc(out, cap = (o + plain)*2));
        if (type == 1) memcpy(out + o, t, plain); else if (!lzo(t, packed, out + o, plain)) goto no; o += plain; }
    free(t); *got = o; return out;
no: free(t); free(out); return 0;
}
static u32 r32(lot *l) { u32 v = 0; if (l->p + 4 > l->dn) l->bad = 1; else memcpy(&v, l->d + l->p, 4); l->p += 4; return v; }
static void dir(lot *l, char *path, size_t len, int deep) {
    if (deep > 40) l->bad = 1;
    for (int what = 0; what < 2; what++) for (u32 n = r32(l); n && !l->bad; n--) {
        u32 c = l->p < l->dn ? l->d[l->p] : 0, wide = l->v1 ? 2 : 1, e = c/wide; if (l->p + 1 + c > l->dn || len + e + 2 > 299) { l->bad = 1; return; } for (u32 k = 0; k < e; k++) path[len + k] = (char)l->d[l->p + 1 + wide*k]; path[len + e] = 0; l->p += 1 + c;
        if (what) { path[len + e] = '/'; path[len + e + 1] = 0; dir(l, path, len + e + 1, deep + 1); continue; }
        if (l->v1) r32(l); u32 size = r32(l), at = r32(l), flags = r32(l); if (!l->v1) r32(l); if (l->n == l->cap) l->fs = must(realloc(l->fs, (size_t)(l->cap = l->cap*2 + 256)*sizeof(file)));
        file *f = &l->fs[l->n++]; snprintf(f->path, sizeof f->path, "%s", path); f->size = size; f->at = at; f->flags = flags; }
}
static int open_lot(lot *l, const char *path) {
    memset(l, 0, sizeof *l); if (!(l->f = fopen(path, "rb"))) return 0; u32 n = 0; fseeko(l->f, -4, SEEK_END); u64 end = (u64)ftello(l->f); if (fread(&n, 4, 1, l->f) != 1 || n > end || n < 16) return 0;
    u8 *b = must(malloc(n)); fseeko(l->f, (off_t)(end - n), SEEK_SET); if (fread(b, 1, n, l->f) != n) return 0; size_t got, skip = 0;
    /* encrypted: a plain block with 1, the magic number, flags with bit 0 set and the key; then a 0 and the directory itself */
    if (b[0] == 0x81 && g32(b, n, 3) == 1 && g32(b, n, 7) == 0xbeefface && (g32(b, n, 11) & 1)) { l->key = g32(b, n, 15) ^ (u32)((end - n)*(end - n)*13); skip = 20; }
    u8 *d = blocks(b + skip, n - skip, l->key, 0, &got); free(b); if (!d) return 0; l->d = d; l->dn = got; if (skip) l->v1 = 1; else { u32 v = r32(l); if (v == 1) { l->v1 = 1; v = r32(l); r32(l); } if (v != 0xbeefface) return 0; } char path_[300] = ""; dir(l, path_, 0, 0); return !l->bad;
}
static u8 *read_file(lot *l, const file *f) {
    u8 *r; size_t got; if (f->size > 1u << 28) return 0; fseeko(l->f, f->at, SEEK_SET); if (f->flags & 1) { r = must(malloc(f->size + 8)); if (fread(r, 1, f->size, l->f) == f->size) return r; free(r); return 0; }
    size_t n = (size_t)f->size*2 + 4096; u8 *b = must(malloc(n)); n = fread(b, 1, n, l->f); r = blocks(b, n, l->key, f->size, &got); free(b); if (r && got < f->size) { free(r); r = 0; } return r;
}

/* ---- pictures (tools/s8.py) and what is to be drawn */
static u64 mix(u64 h, const u8 *p, size_t n) { for (; n >= 8; n -= 8, p += 8) { u64 v; memcpy(&v, p, 8); h = (h ^ v)*0x9E3779B97F4A7C15ull; h ^= h >> 29; } if (n) { u64 v = 0; memcpy(&v, p, n); h = (h ^ v ^ (u64)n << 56)*0x9E3779B97F4A7C15ull; h ^= h >> 32; } return h; }
typedef struct { u64 key; int w, h, soft, solid, rank; u8 *px, *al; u16 pal[256]; } picture;       /* px: colour numbers */
static picture *pic; static int npic, cpic;
typedef struct { char dir[300]; u8 pal[512]; int from; } palette;
static const u8 *own_palette(const u8 *b, size_t n) { u32 p = g32(b, n, 0x20), q = g32(b, n, p); return p < q && q <= p + 16 && (size_t)q + 512 <= n && b[q] == 0x1f && b[q+1] == 0xf8 ? b + q : 0; }
static int like(const char *s, const char *end) { size_t a = strlen(s), b = strlen(end); return a >= b && !SDL_strcasecmp(s + a - b, end); }
static void up(char *d) { char *c = strrchr(d, '/'); if (c) *c = 0; else *d = 0; }
static void add_picture(const u8 *b, u32 from, u32 to, int w, int h, const u8 *ix, const u8 *al, const u8 *pal, int rank) {
    u64 key = mix(mix(1, b + from + 4, to - from - 4), pal + 2, 510); static u32 *tab; static u32 cap; if (!tab) tab = must(calloc(cap = 1 << 18, 4));        /* tab: which fingerprints there are */
    u32 k = (u32)key & (cap - 1); for (; tab[k]; k = (k + 1) & (cap - 1)) if (pic[tab[k] - 1].key == key) return; if (npic > 100000) return;
    if (npic == cpic) pic = must(realloc(pic, (size_t)(cpic = cpic*2 + 1024)*sizeof *pic)); picture *p = &pic[npic++]; tab[k] = (u32)npic; size_t n = (size_t)(w*h);
    *p = (picture){.key = key, .w = w, .h = h, .solid = 1, .rank = rank, .px = must(malloc(n)), .al = must(malloc(n))}; memcpy(p->px, ix, n); memcpy(p->al, al, n); memcpy(p->pal, pal, 512);
    for (size_t j = 0; j < n; j++) { if (al[j] != 255) p->solid = 0; if (al[j] && al[j] != 255) p->soft = 1; }
}
static void frames(const u8 *b, size_t n, u32 most, const palette *pals, int npal, const char *where, int rank) {
    u32 p = g32(b, n, 0x20), t = g32(b, n, 0x24), first = g32(b, n, t); if (p > t && p < first) first = p; if (first <= t) return; const u8 *own = own_palette(b, n);
    for (u32 k = 0, c = (first - t)/4, good = 0; k < c && good < most; k++) { u32 f = g32(b, n, t + 4*k); if ((size_t)f + 0x11 >= n) continue; int top = b[f+4] | b[f+5] << 8, bot = b[f+6] | b[f+7] << 8, left = b[f+8] | b[f+9] << 8, right = b[f+10] | b[f+11] << 8, w = right - left, h = bot - top;
        if (w <= 0 || h <= 0 || w > 2048 || h > 2048 || b[f+0x10]) continue; u8 *ix = must(calloc((size_t)(w*h), 1)), *al = must(calloc((size_t)(w*h), 1)); size_t q = f + 0x11; int x = 0, y = 0;
        while (y < h && q < n) { u32 o = b[q++], c_ = o >> 2; if ((o & 3) == 3) { if (++c_ + (u32)x > (u32)w || q + c_ > n) break; memcpy(ix + y*w + x, b + q, c_); memset(al + y*w + x, 255, c_); q += c_; x += (int)c_; }
            else if (o & 1) { if (q >= n) break; if (x < w) { ix[y*w + x] = b[q]; al[y*w + x] = (u8)(255*(32 - SDL_min(c_, 32))/32); } q++; x++; } else if (o & 2) { y++; x = (int)c_; } else x += (int)c_; }
        if (y >= h) { good++; if (own) add_picture(b, f, (u32)q, w, h, ix, al, own, rank); else { char d[300]; snprintf(d, sizeof d, "%s", where); for (;;) { int hit = 0; for (int j = 0; j < npal; j++) if (!SDL_strcasecmp(pals[j].dir, d)) { hit = 1; add_picture(b, f, (u32)q, w, h, ix, al, pals[j].pal, rank); } if (hit || !*d) break; up(d); } } }
        free(ix); free(al); }
}
static int head(const char *p) { const char *a = strchr(p, '/'), *b = a ? strchr(a + 1, '/') : 0; return !SDL_strncasecmp(p, "Characters/", 11) && b && !SDL_strncasecmp(b, "/Head/", 6); }
static int base(const char *p) { static const char *d[] = {"Fonts/", "Interface/", "Items/", "Misc/", "Spells/"}; for (int k = 0; k < 5; k++) if (!SDL_strncasecmp(p, d[k], strlen(d[k]))) return 1; return 0; }
static int gather(const char *game) {
    static const char *names[] = {"Base.lot", "Samurai.lot", "Characters.lot", "Patch2.lot"}; lot L[4]; char p[1200]; palette *all = 0; int np = 0, first = 0, cap = 0;
    for (int a = 0; a < 4; a++) { snprintf(p, sizeof p, "%s/LotFiles/%s", game, names[a]); if (!open_lot(&L[a], p)) { printf("%s could not be read.\n", names[a]); return 0; }
        if (a == 3) { int own = 0; for (int k = 0; k < np; k++) if (all[k].from == 0) all[own++] = all[k]; np = own; first = 0; } else first = np;        /* the patch's pictures without colours use Base's too */
        for (int k = 0; k < L[a].n; k++) { file *f = &L[a].fs[k]; const char *s = strrchr(f->path, '/'); s = s ? s + 1 : f->path; if (!like(s, ".s8") || !(!SDL_strncasecmp(s, "pal_", 4) || f->size == 578 || f->size == 580)) continue;
            u8 *b = read_file(&L[a], f); const u8 *q = b ? own_palette(b, f->size) : 0; if (q) { if (np == cap) all = must(realloc(all, (size_t)(cap = cap*2 + 64)*sizeof *all)); palette *t = &all[np++]; t->from = a; snprintf(t->dir, sizeof t->dir, "%s", f->path); up(t->dir); if (!strchr(f->path, '/')) t->dir[0] = 0; memcpy(t->pal, q, 512); } free(b); }
        for (int k = 0; k < L[a].n; k++) { file *f = &L[a].fs[k]; const char *s = strrchr(f->path, '/'); s = s ? s + 1 : f->path; if (!like(s, ".s8") || !SDL_strncasecmp(s, "pal_", 4) || !(a == 3 || (a ? head(f->path) : base(f->path)))) continue;
            u8 *b = read_file(&L[a], f); if (!b) { printf("%s in %s could not be read.\n", f->path, names[a]); return 0; } char d[300]; snprintf(d, sizeof d, "%s", f->path); up(d); if (!strchr(f->path, '/')) d[0] = 0;
            frames(b, f->size, a == 3 ? 256 : ~0u, all + first, np - first, d, a == 3 || !SDL_strncasecmp(f->path, "Fonts", 5) || !SDL_strncasecmp(f->path, "Interface", 9) ? 0 : 1); free(b); }        /* 256: a Korean font's Western letters */
        fclose(L[a].f); free(L[a].fs); free((void *)L[a].d); }
    free(all); return npic;
}

/* ---- the network, on the graphics card. Planes of 4 halves with an empty border. */
enum { N_ = 4, LX = 60, LY = 1 };       /* as in wino.comp's MULTIPLY */
enum { T = 240, P = 16, CHUNK = T - 2*P, BA = 0, BB = 16, BC = 32, BG = 48, BE = 64, BIN = 96, PLANES = 97, Q = T/4 };
static SDL_GPUDevice *dev; static SDL_GPUComputePipeline *pipe_[4]; static SDL_GPUBuffer *weights, *fast, *squares, *joined, *low, *mid, *hi, *hi2, *res; static SDL_GPUTransferBuffer *in_, *out_;
static u16 half(float f) { union { float f; u32 u; } v = {f}; u32 s = v.u >> 16 & 0x8000, e = v.u >> 23 & 255, m = v.u & 0x7fffff; if (e < 113) return e < 102 ? (u16)s : (u16)(s | ((m | 0x800000) >> (126 - e)) >> 0); if (e > 142) return (u16)(s | 0x7bff); u32 r = (e - 112) << 10 | m >> 13; r += m >> 12 & 1; return (u16)(s | r); }
static float whole(u16 h) { u32 s = (u32)(h & 0x8000) << 16, e = h >> 10 & 31, m = h & 1023; union { u32 u; float f; } v; if (!e) { v.f = (float)m/16777216; v.u |= s; return v.f; } v.u = s | (e + 112) << 23 | m << 13; return v.f; }
static SDL_GPUBuffer *buffer(size_t n, int read_only) { return SDL_CreateGPUBuffer(dev, &(SDL_GPUBufferCreateInfo){read_only ? SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ : SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE, (Uint32)n, 0}); }
static int fill(SDL_GPUBuffer *b, const u8 *data, size_t n) {          /* data 0: zeros */
    enum { STEP = 16 << 20 }; SDL_GPUTransferBuffer *t = SDL_CreateGPUTransferBuffer(dev, &(SDL_GPUTransferBufferCreateInfo){SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, STEP, 0}); if (!t) return 0;
    for (size_t o = 0; o < n; o += STEP) { size_t k = SDL_min(n - o, STEP); void *m = SDL_MapGPUTransferBuffer(dev, t, false); if (!m) return 0; if (data) memcpy(m, data + o, k); else memset(m, 0, k); SDL_UnmapGPUTransferBuffer(dev, t);
        SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev); SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb); SDL_UploadToGPUBuffer(cp, &(SDL_GPUTransferBufferLocation){t, 0}, &(SDL_GPUBufferRegion){b, (Uint32)o, (Uint32)k}, false); SDL_EndGPUCopyPass(cp);
        SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cb); if (!f) return 0; SDL_WaitForGPUFences(dev, true, &f, 1); SDL_ReleaseGPUFence(dev, f); }
    SDL_ReleaseGPUTransferBuffer(dev, t); return 1;
}
/* The weights of the 345 convolutions inside the blocks and the one after them, for shaders/wino.comp. */
static u8 *transform(const u8 *w, size_t *n) {
    static const float G[6][3] = {{1/4.f, 0, 0}, {-1/6.f, -1/6.f, -1/6.f}, {-1/6.f, 1/6.f, -1/6.f}, {1/24.f, 1/12.f, 1/6.f}, {1/24.f, -1/12.f, 1/6.f}, {0, 0, 1}}; static float K[36][9]; for (int f = 0; f < 36; f++) for (int k = 0; k < 9; k++) K[f][k] = G[f/6][k/3]*G[f%6][k%3];
    u16 *o = must(malloc(*n = 132562944)), *d = o; const u16 *s = (const u16 *)w + 4*9*64 + 4*32;       /* after the first convolution */
    for (int c = 0; c < 346; c++) { int last = c % 5 == 4 || c == 345, in = c == 345 ? 16 : 16 + 8*(c % 5), out = last ? 4 : 2;
        for (int z = 0; z < out; z++) { for (int g = 0; g < in; g++) { const u16 *a = s + g*9*64; float v[9][64]; for (int k = 0; k < 9; k++) for (int j = 0; j < 64; j++) v[k][j] = whole(a[k*64 + j]);
                for (int f = 0; f < 36; f++) { u16 *t = d + (f*in + g)*64; for (int j = 0; j < 64; j++) { float q = 0; for (int k = 0; k < 9; k++) q += K[f][k]*v[k][j]; t[j] = half(q); } } }
            s += in*9*64; d += in*36*64; }
        s += out*16*2; }
    return (u8 *)o;
}
static const char *net_start(const char *model) {
    size_t n; u8 *w = SDL_LoadFile(model, &n); if (!w || n != 33439296) return "The network's file is missing or damaged.";
    if (!SDL_Init(SDL_INIT_VIDEO)) { SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen"); if (!SDL_Init(SDL_INIT_VIDEO)) return SDL_GetError(); }
    const char *e = gpu_compute(&dev, pipe_); if (e) return e;
    size_t t = (T + 2)*(T + 2)*8, m = (2*T + 2)*(2*T + 2)*8, b = (4*T + 2)*(4*T + 2)*8; weights = buffer(n, 1); low = buffer(t*PLANES, 0); mid = buffer(m*16, 0); hi = buffer(b*16, 0); hi2 = buffer(b*16, 0); res = buffer(b, 0); size_t nf; u8 *wf = transform(w, &nf); fast = buffer(nf, 1); squares = buffer((size_t)Q*Q*36*8*48, 0); joined = buffer((size_t)Q*Q*36*8*16, 0);
    in_ = SDL_CreateGPUTransferBuffer(dev, &(SDL_GPUTransferBufferCreateInfo){SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, (Uint32)t, 0}); out_ = SDL_CreateGPUTransferBuffer(dev, &(SDL_GPUTransferBufferCreateInfo){SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, (Uint32)b, 0});
    if (!fast || !squares || !joined || !fill(fast, wf, nf) || !weights || !low || !mid || !hi || !hi2 || !res || !in_ || !out_ || !fill(weights, w, n) || !fill(low, 0, t*PLANES) || !fill(mid, 0, m*16) || !fill(hi, 0, b*16) || !fill(hi2, 0, b*16) || !fill(res, 0, b)) return SDL_GetError(); SDL_free(w); free(wf); return 0;
}
static SDL_GPUCommandBuffer *cmd; static int passes, most = 4; static u64 began; static u32 weight; static int lost;
static double spent[5]; static int timing = -1;
static void submit(void) {      /* small portions: a graphics card that is busy for seconds is taken for dead, and the screen would stand still */
    if (!cmd) return; SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd); cmd = 0; if (!f) { lost = 1; return; } if (!SDL_WaitForGPUFences(dev, true, &f, 1)) lost = 1; SDL_ReleaseGPUFence(dev, f);
    double ms = (double)(SDL_GetTicksNS() - began)/1e6; if (passes == most) most = SDL_clamp((int)(most*SDL_clamp(60/(ms + .1), .3, 2)), 1, 60); passes = 0; }
typedef struct { Sint32 size[4], src[4], dst[4], more[4]; float k[4]; } params;
static void conv(SDL_GPUBuffer *s, int sw, int from, int nf, int then, int ni, SDL_GPUBuffer *d, int dw, int to, int no, float slope, float scale, int add, int add2, float scale2) {
    if (!cmd) { cmd = SDL_AcquireGPUCommandBuffer(dev); began = SDL_GetTicksNS(); if (!cmd) { lost = 1; return; } } int o4 = (no + 3)/4*4, shift = dw == sw ? 0 : 1; u32 nw = (u32)(o4*ni*18);
    params p = {{dw, dw, sw, sw}, {from, nf, then, ni}, {to, no, (Sint32)weight, (Sint32)(weight + nw)}, {add, add2, shift, 0}, {slope, scale, scale2, 0}}; weight += nw + (u32)o4;
    SDL_PushGPUComputeUniformData(cmd, 0, &p, sizeof p); SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cmd, 0, 0, (SDL_GPUStorageBufferReadWriteBinding[]){{.buffer = s}, {.buffer = d}}, 2); SDL_BindGPUComputePipeline(c, pipe_[0]); SDL_BindGPUComputeStorageBuffers(c, 0, &weights, 1);
    SDL_DispatchGPUCompute(c, (Uint32)(dw + 15)/16, (Uint32)(dw + 15)/16, (Uint32)o4/4); SDL_EndGPUComputePass(c); if (timing > 0) { submit(); spent[dw == T ? 0 : 4] += (double)(SDL_GetTicksNS() - began)/1e6; fprintf(stderr, "ms: first %.0f forward %.0f multiply %.0f back %.0f tail %.0f\n", spent[0], spent[1], spent[2], spent[3], spent[4]); } passes += dw/T*(dw/T); if (passes >= most) { passes = most; submit(); }
}
/* The same in the fast way. forward: planes from.. of low become squares to..; quick: as conv, from the squares, the first of which are 0 to 15 and then the block's own. */
static u32 fastat;
static void step(int which, SDL_GPUBuffer *w, SDL_GPUBuffer *s, SDL_GPUBuffer *d, params *p, int x, int y, int z) {
    if (!cmd) { cmd = SDL_AcquireGPUCommandBuffer(dev); began = SDL_GetTicksNS(); if (!cmd) { lost = 1; return; } }
    SDL_PushGPUComputeUniformData(cmd, 0, p, sizeof *p); SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cmd, 0, 0, (SDL_GPUStorageBufferReadWriteBinding[]){{.buffer = s}, {.buffer = d}}, 2); SDL_BindGPUComputePipeline(c, pipe_[which]); SDL_BindGPUComputeStorageBuffers(c, 0, &w, 1);
    SDL_DispatchGPUCompute(c, (Uint32)x, (Uint32)y, (Uint32)z); SDL_EndGPUComputePass(c); if (timing < 0) timing = getenv("RC_ARTTIME") != 0; if (timing) { submit(); spent[which] += (double)(SDL_GetTicksNS() - began)/1e6; } else if (which != 1 && ++passes >= most) submit(); }
static void forward(int from, int n, int to) { params p = {{T, T, Q, Q*Q}, {from, n, 0, n}, {to, n, 0, 0}, {-1, -1, 0, 0}, {0}}; step(1, weights, low, squares, &p, Q/10, Q/10, n); }
static void quick(int ni, int to, int no, float slope, float scale, int add, int add2, float scale2) {
    params p = {{T, T, Q, Q*Q}, {0, 16, 16, ni}, {0, no, (Sint32)fastat, 0}, {0}, {0}}; fastat += (u32)(no*ni*72); weight += (u32)(no*ni*18); step(2, fast, squares, joined, &p, (Q*Q + N_*LX - 1)/(N_*LX), 36/LY, no/4);
    p = (params){{T, T, Q, Q*Q}, {0}, {to, no, 0, (Sint32)weight}, {add, add2, 0, 0}, {slope, scale, scale2, 0}}; weight += (u32)no; step(3, weights, joined, low, &p, Q/10, Q/10, no); }
/* in: T x T x 3 numbers; out: the same 4x larger, as the card gives it, with a border of one pixel */
static const u16 *net_run(const float *in) {
    u16 *m = SDL_MapGPUTransferBuffer(dev, in_, false); if (!m) return 0; memset(m, 0, (T + 2)*(T + 2)*8); for (int y = 0; y < T; y++) for (int x = 0; x < T; x++) for (int c = 0; c < 3; c++) m[((y + 1)*(T + 2) + x + 1)*4 + c] = half(in[(y*T + x)*3 + c]); SDL_UnmapGPUTransferBuffer(dev, in_);
    cmd = SDL_AcquireGPUCommandBuffer(dev); if (!cmd) return 0; began = SDL_GetTicksNS(); passes = 0; weight = fastat = 0; static int slow = -1; if (slow < 0) slow = getenv("RC_SLOW") != 0; SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd); SDL_UploadToGPUBuffer(cp, &(SDL_GPUTransferBufferLocation){in_, 0}, &(SDL_GPUBufferRegion){low, (T + 2)*(T + 2)*8*BIN, (T + 2)*(T + 2)*8}, false); SDL_EndGPUCopyPass(cp);
    conv(low, T, BIN, 1, 0, 1, low, T, BG, 16, 1, 1, -1, -1, 1); int a = BG, b = BA, c = BB, f = BC;          /* a: where a block starts from; kept until its end */
    for (int k = 0; k < 23 && !lost; k++) { int from[4] = {a, b, c, b};
        for (int r = 0; r < 3; r++) { int s = from[r]; if (!slow) { forward(s, 16, 0); for (int j = 0; j < 4; j++) { quick(16 + 8*j, BE + 8*j, 8, .2f, 1, -1, -1, 1); forward(BE + 8*j, 8, 16 + 8*j); } quick(48, from[r + 1], 16, 1, .2f, s, r == 2 ? a : -1, .2f); continue; }
            for (int j = 0; j < 4; j++) conv(low, T, s, 16, BE, 16 + 8*j, low, T, BE + 8*j, 8, .2f, 1, -1, -1, 1); conv(low, T, s, 16, BE, 48, low, T, from[r + 1], 16, 1, .2f, s, r == 2 ? a : -1, .2f); }
        int t = a == BG ? f : a; a = b; b = c; c = t; }
    if (slow) conv(low, T, a, 16, 0, 16, low, T, b, 16, 1, 1, BG, -1, 1); else { forward(a, 16, 0); quick(16, b, 16, 1, 1, BG, -1, 1); }
    conv(low, T, b, 16, 0, 16, mid, 2*T, 0, 16, .2f, 1, -1, -1, 1); conv(mid, 2*T, 0, 16, 0, 16, hi, 4*T, 0, 16, .2f, 1, -1, -1, 1); conv(hi, 4*T, 0, 16, 0, 16, hi2, 4*T, 0, 16, .2f, 1, -1, -1, 1); conv(hi2, 4*T, 0, 16, 0, 16, res, 4*T, 0, 1, 1, 1, -1, -1, 1);
    if (!cmd) cmd = SDL_AcquireGPUCommandBuffer(dev); if (!cmd) return 0; cp = SDL_BeginGPUCopyPass(cmd); SDL_DownloadFromGPUBuffer(cp, &(SDL_GPUBufferRegion){res, 0, (4*T + 2)*(4*T + 2)*8}, &(SDL_GPUTransferBufferLocation){out_, 0}); SDL_EndGPUCopyPass(cp); submit(); return lost ? 0 : SDL_MapGPUTransferBuffer(dev, out_, false);
}

/* ---- one picture: before and after the network (tools/art.py) */
typedef struct { int p, w, h, left, alpha; float *in; u16 *out; } run;            /* in: w x h x 3; out: 4w x 4h x 3, 65535 = 1 */
typedef struct { run colour, alpha; } work;
static void spread(float *c, const u8 *al, int w, int h) {      /* colours of see-through pixels taken from their neighbours, so outlines don't pick up black */
    size_t n = (size_t)(w*h); u8 *on = must(malloc(n)), *next = must(malloc(n)); int left = 0; for (size_t k = 0; k < n; k++) { on[k] = al[k] != 0; if (!on[k]) { left++; c[3*k] = c[3*k+1] = c[3*k+2] = 0; } }
    for (int t = 0; t < 12 && left; t++) { memcpy(next, on, n); for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { int k = y*w + x; if (on[k]) continue; float s[3] = {0}; int m = 0;
            for (int v = SDL_max(y - 1, 0); v <= SDL_min(y + 1, h - 1); v++) for (int u = SDL_max(x - 1, 0); u <= SDL_min(x + 1, w - 1); u++) if (on[v*w + u]) { m++; for (int j = 0; j < 3; j++) s[j] += c[(v*w + u)*3 + j]; }
            if (m) { next[k] = 1; left--; for (int j = 0; j < 3; j++) c[3*k + j] = s[j]/(float)m; } } memcpy(on, next, n); }
    free(on); free(next);
}
static void before(int p, work *w) {
    picture *q = &pic[p]; size_t n = (size_t)(q->w*q->h); float col[256][3]; for (int k = 0; k < 256; k++) { u32 v = q->pal[k], r = v >> 11, g = v >> 5 & 63, b = v & 31; col[k][0] = (float)(r << 3 | r >> 2)/255; col[k][1] = (float)(g << 2 | g >> 4)/255; col[k][2] = (float)(b << 3 | b >> 2)/255; }
    *w = (work){{.p = p, .w = q->w, .h = q->h}, {.p = p, .w = q->w + 8, .h = q->h + 8, .alpha = 1}}; float *c = w->colour.in = must(malloc(n*12));
    for (size_t k = 0; k < n; k++) for (int j = 0; j < 3; j++) { float v = col[q->px[k]][j]; if (q->al[k] && q->al[k] != 255) v = SDL_min(v/SDL_max((float)q->al[k]/255, .1f), 1); c[3*k + (size_t)j] = v; }     /* half see-through colours are stored darkened */
    spread(c, q->al, q->w, q->h); w->colour.out = must(malloc(n*16*6)); if (q->solid) return; size_t na = (size_t)(w->alpha.w*w->alpha.h); w->alpha.in = must(calloc(na, 12)); w->alpha.out = must(malloc(na*16*6));
    for (int y = 0; y < q->h; y++) for (int x = 0; x < q->w; x++) for (int j = 0; j < 3; j++) w->alpha.in[((y + 4)*w->alpha.w + x + 4)*3 + j] = (float)q->al[y*q->w + x]/255;
}
static float cubic(float x) { x = fabsf(x); return x < 1 ? (1.5f*x - 2.5f)*x*x + 1 : x < 2 ? ((-.5f*x + 2.5f)*x - 4)*x + 2 : 0; }
static float *resize1(const float *s, int w, int h, int c, int nw, int box) {          /* along x, giving nw x h with x and y exchanged */
    float sc = (float)w/(float)nw, fs = SDL_max(sc, 1), sup = (box ? .5f : 2)*fs, *o = must(malloc((size_t)(nw*h*c)*4)), *k = must(malloc(((size_t)sup*2 + 4)*4));
    for (int x = 0; x < nw; x++) { float m = ((float)x + .5f)*sc, sum = 0; int a = SDL_max((int)(m - sup + .5f), 0), b = SDL_min((int)(m + sup + .5f), w); if (b <= a) { a = SDL_min(a, w - 1); b = a + 1; }
        for (int j = a; j < b; j++) { float d = ((float)j - m + .5f)/fs; k[j - a] = box ? (d > -.5f && d <= .5f) : cubic(d); sum += k[j - a]; } if (sum == 0) { k[0] = sum = 1; b = a + 1; }
        for (int y = 0; y < h; y++) for (int q = 0; q < c; q++) { float v = 0; for (int j = a; j < b; j++) v += k[j - a]*s[(y*w + j)*c + q]; o[(x*h + y)*c + q] = v/sum; } }
    free(k); return o;
}
static float *resize(const float *s, int w, int h, int c, int nw, int nh, int box) { float *t = resize1(s, w, h, c, nw, box), *o = resize1(t, h, nw, c, nh, box); free(t); return o; }
static u8 *after(work *w) {      /* RGBA, colour times opacity */
    picture *p = &pic[w->colour.p]; int W = p->w*4, H = p->h*4; size_t n = (size_t)W*(size_t)H; u8 *o = must(malloc(n*4));
    float *lo = resize(w->colour.in, p->w, p->h, 3, W, H, 0), *d = must(malloc(n*12)); for (size_t k = 0; k < n*3; k++) d[k] = lo[k] - (float)w->colour.out[k]/65535;
    float *s = resize(d, W, H, 3, W/16 + 1, H/16 + 1, 1), *f = resize(s, W/16 + 1, H/16 + 1, 3, W, H, 0);        /* keep the original's overall colours */
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { size_t k = (size_t)y*(size_t)W + (size_t)x; float a = 1;
        if (!p->solid) { const u16 *q = w->alpha.out + ((size_t)(y + 16)*(size_t)(W + 32) + (size_t)x + 16)*3; a = (float)(q[0] + q[1] + q[2])/3/65535; if (!p->soft) a = SDL_clamp((a - .5f)*2.5f + .5f, 0, 1); if (a < .02f) a = 0; if (a > .98f) a = 1; }
        for (size_t j = 0; j < 3; j++) { float v = (float)w->colour.out[k*3 + j]/65535 + f[k*3 + j] + GRAIN*d[k*3 + j]; o[k*4 + j] = (u8)(SDL_clamp(v, 0, 1)*a*255 + .5f); } o[k*4 + 3] = (u8)(a*255 + .5f); }
    free(lo); free(d); free(s); free(f); return o;
}

/* ---- the pack, and the threads that finish pictures */
typedef struct { u64 key; u32 off, size; u16 w, h; u32 state; } packed;
static FILE *pk; static packed *entry; static SDL_Mutex *lock; static SDL_Condition *more_, *room; static work queue[256]; static int qh, qt, busy, over, broken; static double drawn_px, all_px;
static void store(int p, const void *file_, size_t n) {
    SDL_LockMutex(lock); fseeko(pk, 0, SEEK_END); u64 at = (u64)ftello(pk); packed e = {pic[p].key, (u32)at, (u32)n, (u16)(pic[p].w*4), (u16)(pic[p].h*4), 0};
    if (at + n > 0xffffffffu || fwrite(file_, 1, n, pk) != n || fflush(pk)) broken = 1; else { fseeko(pk, 8 + 24*(off_t)p, SEEK_SET); if (fwrite(&e, sizeof e, 1, pk) != 1 || fflush(pk)) broken = 1; entry[p] = e; }     /* the entry last: one without its picture would be wrong */
    SDL_UnlockMutex(lock);
}
static int SDLCALL finish(void *x) {
    (void)x; SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    for (;;) { SDL_LockMutex(lock); while (qh == qt && !over) SDL_WaitCondition(more_, lock); if (qh == qt) { SDL_UnlockMutex(lock); return 0; } work w = queue[qt++ & 255]; busy++; SDL_SignalCondition(room); SDL_UnlockMutex(lock);
        picture *p = &pic[w.colour.p]; u8 *o = after(&w); u8 *z = must(malloc((size_t)(p->w*p->h)*80 + 22)); store(w.colour.p, z, qoi_write((u32 *)o, (u32)p->w*4, (u32)p->h*4, z)); free(z); free(o); free(w.colour.in); free(w.colour.out); free(w.alpha.in); free(w.alpha.out); SDL_LockMutex(lock); busy--; SDL_SignalCondition(room); SDL_UnlockMutex(lock); }
}
typedef struct { run *r; work *w; int x, y, cw, ch, tx, ty, tile; } chunk;           /* cw, ch: without the P pixels around it */
static int by_height(const void *a, const void *b) { const chunk *p = a, *q = b; return p->ch != q->ch ? q->ch - p->ch : q->cw - p->cw; }
static int order(const void *a, const void *b) { const picture *p = &pic[*(const int *)a], *q = &pic[*(const int *)b]; return p->rank != q->rank ? p->rank - q->rank : p->h != q->h ? q->h - p->h : p->w != q->w ? q->w - p->w : *(const int *)a - *(const int *)b; }
static int around(int k, int n) { if (n <= P) return SDL_clamp(k, 0, n - 1); return k < 0 ? -k : k >= n ? 2*n - 2 - k : k; }
static void say(void) { static u64 last; u64 t = SDL_GetTicks(); if (t - last < 1000) return; last = t; SDL_LockMutex(lock); double f = drawn_px/SDL_max(all_px, 1); SDL_UnlockMutex(lock); printf("progress %.4f Drawing the sharper interface\n", SDL_min(f, .9999)); fflush(stdout); }
/* Pictures ps[0..n) together: cut into chunks, the chunks laid out on tiles, every tile through the network. */
static int batch(const int *ps, int n) {
    work *w = must(calloc((size_t)n, sizeof *w)); chunk *c = 0; int nc = 0, cc = 0, nt = 0; typedef struct { int y, h, x, tile; } shelf; shelf *sh = 0; int ns = 0; int *used = 0;
    for (int k = 0; k < n; k++) { before(ps[k], &w[k]); for (int a = 0; a < 2; a++) { run *r = a ? &w[k].alpha : &w[k].colour; if (!r->in) continue;
        for (int y = 0; y < r->h; y += CHUNK) for (int x = 0; x < r->w; x += CHUNK) { if (nc == cc) c = must(realloc(c, (size_t)(cc = cc*2 + 256)*sizeof *c)); c[nc++] = (chunk){r, &w[k], x, y, SDL_min(CHUNK, r->w - x), SDL_min(CHUNK, r->h - y)}; r->left++; } } }
    qsort(c, (size_t)nc, sizeof *c, by_height); sh = must(malloc((size_t)(nc + 1)*sizeof *sh)); used = must(calloc((size_t)nc + 1, sizeof *used));
    for (int k = 0; k < nc; k++) { int W = c[k].cw + 2*P, H = c[k].ch + 2*P, s = 0; while (s < ns && (sh[s].h < H || sh[s].x + W > T)) s++;
        if (s == ns) { int t = 0; while (t < nt && used[t] + H > T) t++; if (t == nt) nt++; sh[ns++] = (shelf){used[t], H, 0, t}; used[t] += H; } c[k].tx = sh[s].x; c[k].ty = sh[s].y; c[k].tile = sh[s].tile; sh[s].x += W; }
    float *in = must(malloc(T*T*12)); int ok = 1;
    for (int t = 0; t < nt && ok; t++) { memset(in, 0, T*T*12);
        for (int k = 0; k < nc; k++) if (c[k].tile == t) { run *r = c[k].r; for (int y = -P; y < c[k].ch + P; y++) { int v = around(c[k].y + y, r->h); for (int x = -P; x < c[k].cw + P; x++) memcpy(in + ((c[k].ty + P + y)*T + c[k].tx + P + x)*3, r->in + (v*r->w + around(c[k].x + x, r->w))*3, 12); } }
        const u16 *o = net_run(in); if (!o) { printf("The graphics card stopped: %s\n", SDL_GetError()); ok = 0; break; }
        static u16 *one; if (!one) { one = must(malloc(65536*2)); for (u32 k = 0; k < 65536; k++) { float f = whole((u16)k); one[k] = f > 0 ? (u16)(SDL_min(f, 1)*65535 + .5f) : 0; } }
        for (int k = 0; k < nc; k++) if (c[k].tile == t) { run *r = c[k].r; for (int y = 0; y < c[k].ch*4; y++) { const u16 *s = o + ((size_t)((c[k].ty + P)*4 + y + 1)*(4*T + 2) + (size_t)(c[k].tx + P)*4 + 1)*4; u16 *d = r->out + ((size_t)(c[k].y*4 + y)*(size_t)(r->w*4) + (size_t)c[k].x*4)*3; for (int x = 0; x < c[k].cw*4; x++, s += 4, d += 3) { d[0] = one[s[0]]; d[1] = one[s[1]]; d[2] = one[s[2]]; } } r->left--; if (!r->alpha) drawn_px += c[k].cw*c[k].ch; }
        SDL_UnmapGPUTransferBuffer(dev, out_);
        for (int k = 0; k < n; k++) if (w[k].colour.in && !w[k].colour.left && !w[k].alpha.left) { SDL_LockMutex(lock); while (qh - qt >= 64) SDL_WaitCondition(room, lock); queue[qh++ & 255] = w[k]; w[k].colour.in = 0; SDL_SignalCondition(more_); SDL_UnlockMutex(lock); }
        say(); if (broken) ok = 0; }
    free(in); free(c); free(sh); free(used); free(w); return ok;
}
static int by_key(const void *a, const void *b) { u64 p = ((const packed *)a)->key, q = ((const packed *)b)->key; return p < q ? -1 : p > q; }
static int by_print(const void *a, const void *b) { u64 p = ((const picture *)a)->key, q = ((const picture *)b)->key; return p < q ? -1 : p > q; }
int art_make(const char *game, const char *out, const char *model) {
    char part[1200]; snprintf(part, sizeof part, "%s.part", out); SDL_PathInfo i; if (SDL_GetPathInfo(out, &i)) { printf("progress 1 The sharper interface is ready\n"); return 0; }
    printf("progress 0 Looking through the game's pictures\n"); fflush(stdout); if (!gather(game)) return 1; qsort(pic, (size_t)npic, sizeof *pic, by_print); u32 n = (u32)npic, m = 0; entry = must(calloc(n, sizeof *entry)); lock = SDL_CreateMutex(); more_ = SDL_CreateCondition(); room = SDL_CreateCondition();
    const char *kd = getenv("RC_ARTKEYS"); if (kd) { FILE *f = fopen(kd, "w"); for (int k = 0; k < npic; k++) fprintf(f, "%016llx %d %d\n", (unsigned long long)pic[k].key, pic[k].w, pic[k].h); fclose(f); return 0; }
    u8 h[8]; pk = fopen(part, "r+b"); if (pk && (fread(h, 1, 8, pk) != 8 || memcmp(h, "TODP", 4) || (memcpy(&m, h + 4, 4), m != n) || fread(entry, sizeof *entry, n, pk) != n)) { fclose(pk); pk = 0; memset(entry, 0, n*sizeof *entry); }
    if (!pk) { pk = fopen(part, "w+b"); if (!pk || fwrite("TODP", 1, 4, pk) != 4 || fwrite(&n, 4, 1, pk) != 1 || fwrite(entry, sizeof *entry, n, pk) != n || fflush(pk)) { printf("The art could not be written in the data folder.\n"); return 1; } }
    int *todo = must(malloc(n*sizeof *todo)), nt = 0, had = 0; fseeko(pk, 0, SEEK_END); u64 end = (u64)ftello(pk);
    for (u32 k = 0; k < n; k++) { double a = pic[k].w*pic[k].h; all_px += a; if (entry[k].size && entry[k].key == pic[k].key && (u64)entry[k].off + entry[k].size <= end) { drawn_px += a; had++; } else { memset(&entry[k], 0, sizeof *entry); todo[nt++] = (int)k; } }
    const char *only = getenv("RC_ARTONLY"); if (only) { FILE *f = fopen(only, "r"); unsigned long long x; int o = 0; while (f && fscanf(f, "%llx", &x) == 1) for (u32 k = 0; k < n; k++) if (pic[k].key == x) todo[o++] = (int)k; nt = o; if (f) fclose(f); }       /* tests */
    const char *lim = getenv("RC_ARTMAX"); if (lim && atoi(lim) < nt) nt = atoi(lim); fprintf(stderr, "art: %u pictures, %d already drawn\n", n, had); u64 t0 = SDL_GetTicks();
    if (nt) { qsort(todo, (size_t)nt, sizeof *todo, order); const char *e = net_start(model); if (e) { printf("The graphics card can't draw the art: %s\n", e); return 1; }
        SDL_Thread *th[8]; int c = SDL_clamp(SDL_GetNumLogicalCPUCores()/2, 1, 8); for (int k = 0; k < c; k++) th[k] = SDL_CreateThread(finish, "art", 0); int ok = 1;
        for (int a = 0; a < nt && ok; ) { int b = a; double px = 0; while (b < nt && b - a < 200 && (b == a || (px < 2.5e5 && pic[todo[a]].rank == pic[todo[b]].rank))) { px += pic[todo[b]].w*pic[todo[b]].h; b++; } ok = batch(todo + a, b - a); a = b; }
        SDL_LockMutex(lock); over = 1; SDL_BroadcastCondition(more_); SDL_UnlockMutex(lock); for (int k = 0; k < c; k++) SDL_WaitThread(th[k], 0); if (broken) printf("The art could not be written: is the disk full?\n"); if (!ok || broken) return 1; }
    fprintf(stderr, "art: %.0f s\n", (double)(SDL_GetTicks() - t0)/1000); if (lim || only) { fclose(pk); return 0; }
    qsort(entry, n, sizeof *entry, by_key); fseeko(pk, 8, SEEK_SET); int ok = fwrite(entry, sizeof *entry, n, pk) == n; fseeko(pk, 0, SEEK_SET); ok = ok && fwrite("TODA", 1, 4, pk) == 4; if (fclose(pk) || !ok || !SDL_RenamePath(part, out)) { printf("The art could not be written in the data folder.\n"); return 1; }
    printf("progress 1 The sharper interface is ready\n"); return 0;
}
