/* The game's drawing commands, seen on their way into the sprite library, become a scene for the renderer. */
#include "scene.h"
#include "qoi.h"
#include "funcs.h"
#include "words.h"
#include "sides.h"
#include "morph.h"
#include "gpu.h"
#include <SDL3/SDL.h>
#define W(x) void f_##x(CPU *restrict c, u8 *restrict m)
static int st(void) { static int v = -1; if (v < 0) v = getenv("RC_SPS") != 0; return v; }
static struct { u32 key[4]; u32 n; char s[100]; } tab[4096]; static int nt;
static void count(const char *what, u32 a, u32 b, u32 d) {
    u32 key[4] = {(u32)(uintptr_t)what, a, b, d}; for (int k = 0; k < nt; k++) if (!memcmp(tab[k].key, key, 16)) { tab[k].n++; return; }
    if (nt < 4096) { memcpy(tab[nt].key, key, 16); tab[nt].n = 1; snprintf(tab[nt++].s, 100, "%s %x %x %x", what, a, b, d); }
}
void sps_report(void) { for (int k = 0; k < nt; k++) fprintf(stderr, "SPS %7u  %s\n", tab[k].n, tab[k].s); }

static int inworld;
/* ---- the atlas */
typedef struct { u64 key; u16 layer, x, y, w, h; u16 ramp, tint; u64 gray; u32 *px; } art;       /* ramp: its palette runs evenly from black to tint, as for text */
static art *arts; static u32 nart, capart; static SDL_Mutex *mx; static upload *ups; static int nup, capup;
static struct { int x, y, row; } pg; static int page;
static u64 mix(u64 h, const u8 *p, size_t n) { for (; n >= 8; n -= 8, p += 8) { u64 v; memcpy(&v, p, 8); h = (h ^ v)*0x9E3779B97F4A7C15ull; h ^= h >> 29; } if (n) { u64 v = 0; memcpy(&v, p, n); h = (h ^ v ^ n << 56)*0x9E3779B97F4A7C15ull; h ^= h >> 32; } return h; }
static art *find(u64 key) { if (!capart) { capart = 65536; arts = calloc(capart, sizeof *arts); } u32 k = (u32)(key >> 20) & (capart - 1); while (arts[k].key && arts[k].key != key) k = (k + 1) & (capart - 1); return &arts[k]; }
static void forget(int layer) {         /* the layer is used anew: rebuild the table without it */
    art *o = arts; arts = calloc(capart, sizeof *arts); nart = 0;
    for (u32 k = 0; k < capart; k++) if (o[k].key && (layer < 0 || o[k].layer != layer)) { *find(o[k].key) = o[k]; nart++; } else free(o[k].px); free(o);
}
static void push(upload **a, int *n, int *cap, upload u) { if (*n == *cap) *a = realloc(*a, (size_t)(*cap = *cap ? *cap*2 : 64)*sizeof **a); (*a)[(*n)++] = u; }
static void queue(upload u) { SDL_LockMutex(mx); push(&ups, &nup, &capup, u); SDL_UnlockMutex(mx); }       /* the drawing thread empties it at any time */
static u32 rgba(u32 c) { u32 r = c >> 11, g = c >> 5 & 63, b = c & 31; return (r << 3 | r >> 2) | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2) << 16; }
/* ---- redrawn art: pictures are read and unpacked by a thread of their own; until one is ready the original is shown */
typedef struct { u64 key; u32 off, size; u16 w, h; u32 state; } packed; static packed *pk; static u32 npk; static FILE *pf; static SDL_Semaphore *pq; static u32 want_[4096]; static _Atomic u32 wh, wt; static struct { int x, y, row; } bg; static int bpage; int g_blayers = 2;
static u32 step = 1;                     /* counts the scenes */
static u32 bused[8]; static int bnext = -1;              /* the step that last showed each layer of redrawn art; the one that is being emptied */
static packed *in_pack(u64 key) { u32 a = 0, b = npk; while (a < b) { u32 k = (a + b)/2; if (pk[k].key < key) a = k + 1; else b = k; } return a < npk && pk[a].key == key ? &pk[a] : 0; }
static packed side_[2];                 /* the title screen's sides */
/* Room for a redrawn picture. When all layers are full, the one not shown for longest is used anew: its pictures are originals again at once, and when no scene that can still be drawn shows it, it is free.
   0: not yet, try again after the next step. */
static int stow(packed *p, u32 *px, int w, int h) {
    SDL_LockMutex(mx); if (bg.x + w + 2 > BPAGE) { bg.x = 0; bg.y += bg.row; bg.row = 0; }
    if (bg.y + h + 2 > BPAGE) {
        if (bnext < 0) { for (int k = 0; k < g_blayers; k++) if (k != bpage && (bnext < 0 || bused[k] < bused[bnext])) bnext = k;
            for (u32 k = 0; k < npk + 2; k++) { packed *o = k < npk ? &pk[k] : &side_[k - npk]; if (o->state >= 2 && (o->state >> 2 & 7) == (u32)bnext) o->state = 0; } }
        if (bused[bnext] && step - bused[bnext] < 3) { SDL_UnlockMutex(mx); return 0; }
        bpage = bnext; bnext = -1; bg.x = bg.y = bg.row = 0; }
    p->state = 2 | (u32)bpage << 2 | (u32)(bg.x + 1) << 5 | (u32)(bg.y + 1) << 18; queue((upload){bpage, bg.x + 1, bg.y + 1, w, h, px, 1}); bg.x += w + 2; if (h + 2 > bg.row) bg.row = h + 2; SDL_UnlockMutex(mx); return 1; }
#ifdef __APPLE__
#include <malloc/malloc.h>
#endif
static int unpack(void *x) { (void)x; for (int used = 0;; used = 1) {
#ifdef __APPLE__
    if (used && !SDL_WaitSemaphoreTimeout(pq, 2000)) { malloc_zone_pressure_relief(0, 0); SDL_WaitSemaphore(pq); } else if (!used)       /* macOS keeps the large blocks that were freed, hundreds of MB */
#endif
    SDL_WaitSemaphore(pq); packed *p = &pk[want_[wt++ & 4095]]; void *b = malloc(p->size); fseeko(pf, p->off, SEEK_SET); size_t n = fread(b, 1, p->size, pf);
    int w, h; u32 *px = n == p->size ? qoi_read(b, n, &w, &h) : 0; if (px) free(b); else {        /* tools/art.py makes PNG files */
    SDL_Surface *s = n == p->size ? SDL_LoadPNG_IO(SDL_IOFromConstMem(b, n), true) : 0, *t = s ? SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGBA32) : 0; free(b); if (s) SDL_DestroySurface(s); if (!t) continue;
    w = t->w; h = t->h; px = malloc((size_t)(w*h)*4); for (int y = 0; y < h; y++) memcpy(px + y*w, (u8 *)t->pixels + y*t->pitch, (size_t)w*4); SDL_DestroySurface(t); }
    while (!stow(p, px, w, h)) SDL_Delay(10); } return 0; }
void art_open(const char *path) { u8 h[8]; char part[1200]; snprintf(part, sizeof part, "%s.part", path); if (!(pf = fopen(path, "rb")) && !(pf = fopen(part, "rb"))) return; if (fread(h, 1, 8, pf) != 8 || (memcmp(h, "TODA", 4) && memcmp(h, "TODP", 4))) return; memcpy(&npk, h + 4, 4); pk = calloc(npk, sizeof *pk); if (fread(pk, sizeof *pk, npk, pf) != npk) { npk = 0; return; }
    if (h[3] == 'P') { u32 n = 0; for (u32 k = 0; k < npk; k++) if (pk[k].size) pk[n++] = pk[k]; npk = n; }         /* art.c is not finished: what there is, in the order of the fingerprints as well */
    if (npk) g_blayers = 4; pq = SDL_CreateSemaphore(0); SDL_DetachThread(SDL_CreateThread(unpack, "art", 0)); if (g_verbose) fprintf(stderr, "%u redrawn pictures\n", npk); }
static void from(quad *q, art *a) {
    q->sx = a->x; q->sy = a->y; q->sw = a->w; q->sh = a->h; q->layer = a->layer; q->scale = 1; if (!npk) return; packed *p = in_pack(a->key); if (!p && a->ramp && (p = in_pack(a->gray)) && p->state >= 2) { u32 t = rgba(a->tint); q->lh = 1; q->ox = (float)(t & 255)/255; q->oy = (float)(t >> 8 & 255)/255; q->cw = (float)(t >> 16 & 255)/255; }
    if (!p) { if (st() && !inworld) count("not redrawn", (u32)a->w << 16 | a->h, (u32)(a->key >> 32), (u32)a->key); return; }
    SDL_LockMutex(mx); u32 v = p->state; if (v >= 2) bused[v >> 2 & 7] = step; if (!v && wh - wt < 4000) { p->state = 1; want_[wh++ & 4095] = (u32)(p - pk); SDL_SignalSemaphore(pq); } SDL_UnlockMutex(mx); if (v < 2) return; q->layer = (float)(v >> 2 & 7); q->sx = (float)(v >> 5 & 8191); q->sy = (float)(v >> 18); q->sw = p->w; q->sh = p->h; q->scale = 4;
}
/* One picture of a sprite: header at f, its format at f+0x10. 0: run-length data at f+0x11, solid pixels and single ones with opacity.
   1: light added to what is behind it (spells, flames, arrows), as runs of one colour or of several.
   4: a table of lines at the next multiple of 4; a line is a list of spans, then their data: solid, or pairs of (how much shows through, colour). 3, 5 and 6 are in no archive. */
#define ROW4 u32 l = L32(m, ((f + 0x14) & ~3u) + 4*(u32)y), q = l; if (!l) continue; while (!(L16(m, q + 2) & 0x8000)) q += 4; q += 4;     /* q: the data */ \
    for (int last = 0; !last; l += 4) { int a_ = L16(m, l) & 0x7fff, b_ = L16(m, l + 2) & 0x7fff, solid = L16(m, l) >> 15; last = L16(m, l + 2) >> 15;
static u32 figure, thing_;               /* the thing in the world that draws itself now: one whose movement is known, or any other */
#define TITLE 0x291e05ed233d9d26ull      /* the picture behind the title menu and the options */
enum { FOG = 440, FOGH = 127 }; static u32 *title_low;          /* where a film of fog runs over it, and that part of the picture itself */
static art *sprite(const u8 *m, u32 f, u32 pal) {
    int top = L16(m,f+4), h = L16(m,f+6) - top, left = L16(m,f+8), w = L16(m,f+10) - left; if (h <= 0 || w <= 0 || w > PAGE || h > PAGE) return 0;
    int form = m[f+0x10]; u32 p = f + 0x11; u64 fh; if (form != 0 && form != 1 && form != 4) { count("unknown picture format", (u32)form, 0, 0); return 0; }
    if (form == 4) { fh = mix(4, m + f + 4, 13); for (int y = 0; y < h; y++) { ROW4 u32 n = (u32)(b_ - a_)*(solid ? 1 : 2); fh = mix(mix(fh ^ (u64)y, m + l, 4), m + q, n); q += n; } } }
    else { for (int y = 0; y < h;) { u8 o = m[p++]; if (o & 1) p += (o >> 1 & 1) != form ? (o >> 2) + 1u : 1u; else if (o & 2) y++; } fh = mix(1, m + f + 4, p - f - 4); }
    u64 key = mix(fh, m + pal + 2, 510); art *a = find(key); if (a->key && a->layer != (page + 1) % (DYN - POSES)) return a;       /* what is still in use moves out of the page that is used anew next, while that can still be shown */
    if (nart > capart/2) { forget(-1); a = find(key); }
    if (pg.x + w + 2 > PAGE) { pg.x = 0; pg.y += pg.row; pg.row = 0; }
    if (pg.y + h + 2 > PAGE) { page = (page + 1) % (DYN - POSES); pg.x = pg.y = pg.row = 0; forget(page); a = find(key); }
    nart += !a->key; *a = (art){key, (u16)page, (u16)(pg.x + 1), (u16)(pg.y + 1), (u16)w, (u16)h, 0, 0, 0, a->px};
    { static u16 g[256]; if (!g[255]) for (u32 k = 1; k < 256; k++) g[k] = (u16)((k >> 3) << 11 | (k >> 2) << 5 | k >> 3); u16 t = L16(m, pal + 510); int even = w < 64 && h < 64 && !form;
      for (u32 k = 1; k < 256 && even; k += 9) { u16 v = L16(m, pal + 2*k); static const int sh[] = {11, 5, 0}, mk[] = {31, 63, 31}; for (int c = 0; c < 3; c++) if (abs((v >> sh[c] & mk[c])*255 - (int)k*(t >> sh[c] & mk[c])) > 2*255) even = 0; }
      if (even) { a->ramp = 1; a->tint = t; a->gray = mix(fh, (u8 *)g + 2, 510); } } pg.x += w + 2; if (h + 2 > pg.row) pg.row = h + 2;
    u32 *px = calloc((size_t)(w*h), 4); p = f + 0x11;
    #define PAL(i) rgba(L16(m, pal + 2u*(i)))
    #define PUT(i, al) { u32 _i = (i); if (x >= 0 && x < w) px[y*w + x] = PAL(_i) | (u32)(al) << 24; x++; }
    if (form == 4) { for (int y = 0; y < h; y++) { ROW4 for (int x = a_; x < b_;) if (solid) PUT(m[q++], 255) else { u32 s = m[q]; q += 2; PUT(m[q-1], 255*(32 - (s > 32 ? 32 : s))/32) } } } }
    else if (form == 1) { for (int y = 0, x = 0; y < h;) { u8 o = m[p++]; int n = o >> 2; if ((o & 3) == 3) { u8 v = m[p++]; for (n += 2; n--;) PUT(v, 0) } else if (o & 1) for (n++; n--;) PUT(m[p++], 0) else if (o & 2) { y++; x = n; } else x += n; } }
    else for (int y = 0, x = 0; y < h;) { u8 o = m[p++]; int n = o >> 2;
        if ((o & 3) == 3) for (n++; n--;) PUT(m[p++], 255) else if (o & 1) PUT(m[p++], 255*(32 - (n > 32 ? 32 : n))/32) else if (o & 2) { y++; x = n; } else x += n; }
    if (key == TITLE && !title_low && w == 800 && h == 600) { title_low = malloc(800*FOGH*4); memcpy(title_low, px + 800*FOG, 800*FOGH*4); }
    if ((figure || thing_) && !a->px && w < 300 && h < 300) { a->px = malloc((size_t)(w*h)*4); memcpy(a->px, px, (size_t)(w*h)*4); }
    queue((upload){page, a->x, a->y, w, h, px}); return a;
}

/* ---- scenes: one being recorded, one finished, one being shown */
int g_ext = 160; static int xl, xr, down;      /* how many more pixels of the world are drawn on each side; and for this view, with the panels that cover it: left, right, below */
static scene S[3]; static int rec = 0, done = 1, show = 2, fresh, ready; static u32 mainproc; static float objdx, objdy; static float camx, camy;
#define HASH(id) ((id)*2654435761u >> 19)
typedef struct { u32 id; float x, y; } place; static place *pl[2]; static int npl[2], cappl[2], cur; static struct { u32 id; int k; } *pmap; static float pcx, pcy; static int pworld;
static pointer ptr;
void scene_init(void) { mx = SDL_CreateMutex(); }
void scene_lock(void) { SDL_LockMutex(mx); } void scene_unlock(void) { SDL_UnlockMutex(mx); }
int scene_uploads(upload **u) { *u = ups; int n = nup; ups = 0; nup = capup = 0; return n; }
pointer *scene_pointer(void) { return &ptr; }
static void clear(scene *s) { for (int k = 0; k < s->nup; k++) free(s->up[k].px); s->n = s->nup = s->nps = 0; s->lx = s->ly = s->lrow = s->dx = s->dy = s->drow = 0; s->world = 0; s->camdx = s->camdy = 0; }
static item *add(int z, int pipe, float x, float y, float w, float h) {
    if (w < 0 || h < 0) w = h = 0;
    scene *s = &S[rec]; if (s->n == s->cap) s->it = realloc(s->it, (size_t)(s->cap = s->cap ? s->cap*2 : 1024)*sizeof *s->it);
    item *i = &s->it[s->n]; memset(i, 0, sizeof *i); i->z = z; i->order = s->n++; i->pipe = (u8)pipe; i->world = (u8)inworld; { u32 r = L32(g_mem, mainproc + 4) + 0x24; i->clip[0] = SDL_max((s16)L16(g_mem, r), 0); i->clip[1] = SDL_max((s16)L16(g_mem, r + 4), 0); i->clip[2] = SDL_min((s16)L16(g_mem, r + 2), 800); i->clip[3] = SDL_min((s16)L16(g_mem, r + 6), 600); }    /* Processor::SetInputClipRect */
    i->q = (quad){.x = x - (inworld ? (float)xl : 0), .y = y, .w = w, .h = h, .a = 1, .lx = 1, .scale = 1}; return i;
}
static void grid(quad *q, const u8 *g, int w, int h, int stride, int mul) {      /* store a brightness grid */
    scene *s = &S[rec]; if (w > LW) w = LW; if (s->lx + w > LW) { s->lx = 0; s->ly += s->lrow; s->lrow = 0; } if (s->ly + h > LH) { q->lx = 1; return; }
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { int v = g[y*stride + x]*mul; s->light[(s->ly + y)*LW + s->lx + x] = (u8)(v > 255 ? 255 : v); }
    q->lx = (float)s->lx; q->ly = (float)s->ly; q->lw = (float)w; q->lh = (float)h; s->lx += w; if (h > s->lrow) s->lrow = h;
}
static u32 *bitmap(quad *q, int w, int h) {         /* room for a picture that lives for this scene only */
    scene *s = &S[rec]; if (w <= 0 || h <= 0 || w > PAGE - 2 || h > PAGE - 2) return 0; if (s->dx + w + 2 > PAGE) { s->dx = 0; s->dy += s->drow; s->drow = 0; } if (s->dy + h + 2 > PAGE) return 0;
    u32 *px = malloc((size_t)(w*h)*4); push(&s->up, &s->nup, &s->capup, (upload){DYN, s->dx + 1, s->dy + 1, w, h, px});
    q->sx = (float)(s->dx + 1); q->sy = (float)(s->dy + 1); q->sw = (float)w; q->sh = (float)h; q->layer = DYN; s->dx += w + 2; if (h + 2 > s->drow) s->drow = h + 2; return px;
}
static int wants(u32 proc) { return proc == mainproc; }
static u32 frame_of(const u8 *m, u32 p) { return L32(m, L32(m, L32(m,p)+0x24) + 4*L16(m,p+4)); }
static struct { u32 g, buf; int top, px, py, cw, ch, str, w, h; } lm;       /* the light map; its grid is read when the picture is made */
#define MOVES if (inworld) i->dx = S[rec].camdx + objdx, i->dy = S[rec].camdy + objdy;
/* The title screen was painted for 4:3. Its sides on a wide screen are a picture of our own (assets/title-sides.png: 504 x 2160 for the left, as much for the right, for a screen 3840 x 2160);
   their inner edges fade out over the title's own. */
static int titled;                      /* this scene shows it: 1, with the film 2 */
/* The fog moves and the sides do not: what the middle shows at its edges goes on beside it as in a mirror, and fades into the painting. */
static void title_fog(int z, const u32 *px) {
    enum { IN = 7, W = 133 + IN }; if (!px) return;            /* IN: as far as the painting reaches into the middle */
    for (int k = 0; k < 2; k++) { float x = k ? 800 - IN : IN - W; item *i = add(z, P_OVER, x, FOG, W, FOGH); u32 *d = bitmap(&i->q, W, FOGH); if (!d) { S[rec].n--; return; } i->clip[0] = x; i->clip[1] = FOG; i->clip[2] = x + W; i->clip[3] = FOG + FOGH;
        for (int y = 0; y < FOGH; y++) for (int u = 0; u < W; u++) { int n = (k ? u : W - 1 - u) - IN; float t = 1 - (float)n/(W - IN - 8), a = n < 0 ? 1 : t <= 0 ? 0 : t*t*(3 - 2*t); a *= SDL_min((float)(y + 1)/12, 1); if (n < 0) n = -1 - n;
            u32 v = px[(titled == 1 && y > FOGH - 6 ? FOGH - 6 : y)*800 + (k ? 799 - n : n)], c = 0;       /* without the film the picture's own last lines show, which are ragged */
            for (int b = 0; b < 24; b += 8) c |= (u32)((float)(v >> b & 255)*a + .5f) << b; *d++ = c | (u32)(255*a + .5f) << 24; } }
}
static void title_sides(int z) {
    enum { W = 504, H = 2160 }; static u32 *all; static int tried; if (!g_ext) return;
    if (!tried) { tried = 1; SDL_Surface *s = SDL_LoadPNG_IO(SDL_IOFromConstMem(title_sides_png, title_sides_png_len), true), *t = s ? SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGBA32) : 0;
        if (t && t->w == 2*W && t->h == H && SDL_PremultiplySurfaceAlpha(t, false)) { all = malloc(2*W*H*4); for (int y = 0; y < H; y++) memcpy(all + y*2*W, (u8 *)t->pixels + y*t->pitch, 2*W*4); } else fprintf(stderr, "the title's sides: %s\n", SDL_GetError()); SDL_DestroySurface(s); SDL_DestroySurface(t); }
    if (!all) return;
    for (int k = 0; k < 2; k++) { SDL_LockMutex(mx); u32 v = side_[k].state; if (v >= 2) bused[v >> 2 & 7] = step; SDL_UnlockMutex(mx);
        if (v < 2) { u32 *px = malloc(W*H*4); for (int y = 0; y < H; y++) memcpy(px + y*W, all + y*2*W + k*W, W*4); if (!stow(&side_[k], px, W, H)) { free(px); continue; } SDL_LockMutex(mx); v = side_[k].state; bused[v >> 2 & 7] = step; SDL_UnlockMutex(mx); if (g_verbose) fprintf(stderr, "title side %d made ready\n", k); }
        float w = W/3.6f, x = k ? 800 + 400/3.f - w : -400/3.f; item *i = add(z, P_OVER, x, 0, w, 600); quad *q = &i->q; i->clip[0] = x; i->clip[1] = 0; i->clip[2] = x + w; i->clip[3] = 600;
        q->layer = (float)(v >> 2 & 7); q->sx = (float)(v >> 5 & 8191); q->sy = (float)(v >> 18); q->sw = W; q->sh = H; q->scale = 3.6f; }
}
/* ---- the poses between two drawings of a figure (morph.c), made by threads of their own within a few milliseconds: the drawing thread takes them as soon as they are there, in the middle of a step.
   Until then, or if the drawings are too different, the figure changes half-way. They have layers of the atlas to themselves. */
enum { PAIRS = 16384 }; typedef struct { s16 dx, dy; u16 x, y, w, h; } slot;
typedef struct { u64 key; int state; u32 turn; int layer; slot p[3]; } pair;      /* state 1: being made, 2: there, 3: too different; dx, dy: from the later drawing's corner */
typedef struct job { u64 key; int w, h, x, y, fire; u32 *a, *b, *out[3]; float bad; struct job *next; } job;
static pair *pairs; static int npair; static job *todo, *made; static int ntodo; static SDL_Mutex *jm; static SDL_Semaphore *js; static struct { int x, y, row; } mg; static int mpage; static u32 turn[LAYERS];
static u32 changes, inbetween, differ; static double waited;        /* for the log */
#define LIMIT .45f
static pair *pair_of(u64 key) { u32 k = (u32)(key >> 24) & (PAIRS - 1); while (pairs[k].key && pairs[k].key != key) k = (k + 1) & (PAIRS - 1); return &pairs[k]; }
static int poser(void *x) { (void)x;      /* not at a low priority: a busy machine would not run them at all, and a pose is of use for 50 ms */
    for (;;) { SDL_WaitSemaphore(js); SDL_LockMutex(jm); job *j = todo; if (j) { todo = j->next; ntodo--; } SDL_UnlockMutex(jm); if (!j) continue;        /* the newest first */
        for (int k = 0; k < 3; k++) j->out[k] = calloc((size_t)(j->w*j->h), 4); j->bad = morph(j->a, j->b, j->w, j->h, 3, j->out, LIMIT, j->fire); free(j->a); free(j->b); SDL_LockMutex(jm); j->next = made; made = j; SDL_UnlockMutex(jm); } return 0; }
static int poses_on(void) { static int v = -1; if (v < 0) { const char *e = getenv("RC_POSES"); int on = !e || atoi(e); if (on) { SDL_Mutex *q = SDL_CreateMutex(); js = SDL_CreateSemaphore(0); mpage = DYN - POSES; SDL_LockMutex(mx); pairs = calloc(PAIRS, sizeof *pairs); jm = q; SDL_UnlockMutex(mx); int n = SDL_clamp(SDL_GetNumLogicalCPUCores()/3, 1, 4); while (n--) SDL_DetachThread(SDL_CreateThread(poser, "poses", 0)); } v = on; } return v; }
/* the layer that is used anew next counts as gone already, as a picture on its way may still show what is in it */
static int there(const pair *r) { return r->state == 2 && r->turn == turn[r->layer] && r->layer != (mpage + 1 == DYN ? DYN - POSES : mpage + 1); }
/* the drawing thread, with the lock of the pictures: what is ready goes to the atlas */
static void poses_ready(void) { job *j = made; made = 0; while (j) { pair *p = pair_of(j->key); int ok = j->bad <= LIMIT; if (p->key) p->state = ok ? 2 : 3; else ok = 0;
        int bx[3][4], room = 0, high = 0; for (int k = 0; ok && k < 3; k++) { u32 *o = j->out[k]; int x0 = j->w, y0 = j->h, x1 = 0, y1 = 0; for (int y = 0; y < j->h; y++) for (int x = 0; x < j->w; x++) if (o[y*j->w + x]) { x0 = SDL_min(x0, x); x1 = SDL_max(x1, x + 1); y0 = SDL_min(y0, y); y1 = SDL_max(y1, y + 1); } if (x1 <= x0) x0 = y0 = 0, x1 = y1 = 1;
            bx[k][0] = x0; bx[k][1] = y0; bx[k][2] = x1 - x0; bx[k][3] = y1 - y0; room += x1 - x0 + 2; high = SDL_max(high, y1 - y0 + 2); }
        if (ok) { if (mg.x + room > PAGE) { mg.x = 0; mg.y += mg.row; mg.row = 0; } if (mg.y + high > PAGE) { mpage = mpage + 1 == DYN ? DYN - POSES : mpage + 1; turn[mpage]++; mg.x = mg.y = mg.row = 0; } p->layer = mpage; p->turn = turn[mpage]; mg.row = SDL_max(mg.row, high); }
        for (int k = 0; k < 3; k++) { if (ok) { int w = bx[k][2], h = bx[k][3]; u32 *px = malloc((size_t)(w*h)*4); for (int y = 0; y < h; y++) memcpy(px + y*w, j->out[k] + (y + bx[k][1])*j->w + bx[k][0], (size_t)w*4);
                p->p[k] = (slot){(s16)(bx[k][0] + j->x), (s16)(bx[k][1] + j->y), (u16)(mg.x + 1), (u16)(mg.y + 1), (u16)w, (u16)h}; queue((upload){mpage, mg.x + 1, mg.y + 1, w, h, px}); mg.x += w + 2; } free(j->out[k]); }
        job *d = j; j = j->next; free(d); } }
/* a drawing at dx, dy from the upper left corner of the one now, at the moment t. A shadow is the drawing at half its height, leaning, its lower edge where the figure's is */
static quad posed(const pose *p, int dx, int dy, int w, int h, int sx, int sy, int layer, float t) { quad q = p->q[0]; const quad *n = &p->now; q.sx = (float)sx; q.sy = (float)sy; q.sw = (float)w; q.sh = (float)h; q.layer = (float)layer; q.scale = 1;
    if (p->shadow) { float foot = p->was + (p->tall - p->was)*t, up = (foot - (float)(dy + h))/2, s = n->shear < 0 ? -1.f : 1.f; q.x = n->x + (float)dx + s*up; q.y = n->y - p->tall/2 + foot - up - (float)h/2; q.w = (float)w; q.h = (float)h/2; q.shear = s*(float)h/2; return q; }
    q.x = n->x + (float)dx; q.y = n->y + (float)dy; q.w = (float)w; q.h = (float)h; if (q.lw > 0) { q.ox = n->ox + (float)dx; q.oy = n->oy + (float)dy; } return q; }
void scene_poses(scene *s) { if (!pairs || !s) return; SDL_LockMutex(jm); poses_ready();
    for (int k = 0; k < s->nps; k++) { pose *p = &s->ps[k]; if (!p->seen) { p->seen = 1; changes++; } if (!p->key) continue; pair *r = pair_of(p->key); if (r->state == 3) { differ++; p->key = 0; continue; } if (!r->key || !there(r)) continue;
        for (int i = 0; i < 3; i++) { slot *a = &r->p[i]; p->q[i+1] = posed(p, a->dx, a->dy, a->w, a->h, a->x, a->y, r->layer, (float)(i + 1)/4); } p->key = 0; inbetween++; waited += (double)(SDL_GetTicksNS() - s->when)/1e6; }
    SDL_UnlockMutex(jm); }
void poses_report(void) { if (changes) fprintf(stderr, "poses: %u changes of drawing, %u%% with poses between, on average %.1f ms after the step began, %u%% too different\n", changes, inbetween*100/changes, waited/(inbetween ? inbetween : 1), differ*100/changes); }
/* every sprite of the things in the world, this step's and the last one's: found again by thing, kind and number */
typedef struct { u64 id, key; u32 step; s16 l, t; float x, y; int pose; } spr; enum { SPRS = 8192 }; static spr sp[2][SPRS];
static spr *spr_of(u64 id, u32 at) { spr *b = sp[at & 1]; u32 k = (u32)(id >> 24) & (SPRS - 1), n = 0; while (b[k].step == at && b[k].id != id && n++ < SPRS) k = (k + 1) & (SPRS - 1); return &b[k]; }
static void between(item *i, art *b, u32 type, int form, float x, float y, int left, int top) { u32 who = figure ? figure : thing_; if (!who || !inworld || npl[cur] > 4000) return; int kind = type == 9 ? 1 : type == 7 ? 2 : 0;
    u64 id = 0; spr *me = 0, *was; for (u32 n = 0; n < 64; n++) { u32 w[4] = {who, (u32)kind, n, figure != 0}; id = mix(7, (u8 *)w, 16); me = spr_of(id, step); if (me->step != step) break; } if (me->step == step) return;
    *me = (spr){id, b->key, step, (s16)left, (s16)top, x + camx, y + camy, 0}; was = spr_of(id, step - 1); if (was->step != step - 1 || !pworld) return;
    float mx_ = was->x - me->x, my_ = was->y - me->y; if (mx_*mx_ + my_*my_ > 90*90) return; if (!figure) { i->dx += mx_; i->dy += my_; }
    if (was->key == b->key || !g_smooth || !poses_on()) return; art *a = find(was->key); if (!a->key) return; int dx = was->l - left, dy = was->t - top, fire = kind == 2 || form == 1; if (abs(dx) > 200 || abs(dy) > 200) return;
    scene *s = &S[rec]; if (s->nps == s->capps) s->ps = realloc(s->ps, (size_t)(s->capps = s->capps ? s->capps*2 : 64)*sizeof *s->ps); pose *p = &s->ps[s->nps++]; i->pose = me->pose = s->nps; p->now = i->q; for (int k = 0; k < 4; k++) p->q[k] = i->q; p->key = 0; p->seen = 0; p->shadow = kind == 1; p->tall = b->h; p->was = (float)(dy + a->h);
    p->q[0] = p->q[1] = posed(p, dx, dy, a->w, a->h, a->x, a->y, a->layer, 0); if (kind == 1) return;       /* a shadow has the shapes of its figure, which comes next */
    int where[3] = {dx, dy, fire}; u64 key = mix(mix(b->key, (u8 *)&a->key, 8), (u8 *)where, 12) | 1; p->key = key;
    if (!kind) { u32 w[4] = {who, 1, 0, figure != 0}; spr *sh = spr_of(mix(7, (u8 *)w, 16), step); if (sh->step == step && sh->pose && sh->l == left && sh->t == top) s->ps[sh->pose - 1].key = key; }
    SDL_LockMutex(jm); if (npair > PAIRS/2) {      /* also with work on its way: that finds its place gone and is dropped */ memset(pairs, 0, PAIRS*sizeof *pairs); npair = 0; } pair *r = pair_of(key); int need = r->state == 0 || (r->state == 2 && !there(r)); if (!a->px || !b->px) need = 0; if (need) { if (!r->key) { r->key = key; npair++; } r->state = 1; } SDL_UnlockMutex(jm); if (!need) return;
    enum { E = 4 }; job *j = calloc(1, sizeof *j); int x0 = SDL_min(dx, 0) - E, y0 = SDL_min(dy, 0) - E; j->key = key; j->fire = fire; j->x = x0; j->y = y0; j->w = SDL_max(dx + a->w, b->w) + E - x0; j->h = SDL_max(dy + a->h, b->h) + E - y0; j->a = calloc((size_t)(j->w*j->h), 4); j->b = calloc((size_t)(j->w*j->h), 4);
    for (int k = 0; k < a->h; k++) memcpy(j->a + (k + dy - y0)*j->w + dx - x0, a->px + k*a->w, (size_t)a->w*4); for (int k = 0; k < b->h; k++) memcpy(j->b + (k - y0)*j->w - x0, b->px + k*b->w, (size_t)b->w*4);
    SDL_LockMutex(jm); j->next = todo; todo = j; if (++ntodo > 64) {      /* the oldest is of no use any more */ job **l = &todo; while ((*l)->next) l = &(*l)->next; job *o = *l; *l = 0; ntodo--; pair *q = pair_of(o->key); if (q->key) q->state = 0; free(o->a); free(o->b); free(o); } SDL_UnlockMutex(jm); SDL_SignalSemaphore(js); }
static void draw_sprite(const u8 *m, u32 p) {
    u32 f = frame_of(m, p), t = L32(m,p+0x10), par = L32(m,p+0x14); int x = (s16)L16(m,p+6), y = (s16)L16(m,p+10);
    int top = L16(m,f+4), h = L16(m,f+6) - top, left = L16(m,f+8), w = L16(m,f+10) - left; art *a = sprite(m, f, L32(m,p+0x18)); if (!a) return;
    if (t == 9 && !inworld && L8(m, f+0x11) == (u8)((w-1) << 2 | 3)) return;       /* the portraits' shadows never show in the original either */
    if (t == 9) { int half = h/2, dir = (int)L32(m,par), base = y + L16(m,f+6) + (int)L32(m,par+4);
        item *i = add(L16(m,p+8), P_SUB, (float)(x + left), (float)(base - half), (float)w, (float)half); from(&i->q, a); i->q.mode = M_SHADOW; i->q.shear = (float)(dir ? -half : half);
        i->q.r = (float)(31 - L8(m,par+8))/31; i->q.g = (float)(63 - 2*L8(m,par+9))/63; i->q.b = (float)(31 - L8(m,par+10))/31; MOVES between(i, a, t, 0, (float)x, (float)y, left, top); return; }
    if (st() && L16(m, p+12)) count("sprite flags", L16(m, p+12), t, m[f+0x10]); if (st() && m[f+0x10]) count("format, type", m[f+0x10], t, 0);
    item *i = add(L16(m,p+8), P_OVER, (float)(x + left), (float)(y + top), (float)w, (float)h); quad *q = &i->q; from(q, a); MOVES 
    #define ADDC q->r = (float)(s8)L8(m,par)/31; q->g = (float)(s8)L8(m,par+1)*2/63; q->b = (float)(s8)L8(m,par+2)/31;
    switch (t) {
        case 0: case 1: if (L16(m, p+12) & 8) q->a = (float)(s16)L16(m, p+0x14)/32; break;       /* see-through as a whole: walls the party is behind */
        case 3: ADDC break;
        case 8: ADDC q->a = (float)L8(m,par+3)/32; break;
        case 6: q->lx = (float)L8(m,par)/32; break;
        case 7: if (L32(m,par) + 4096 - lm.buf > 8192) { u32 g = L32(m,par) + (u32)left; q->cw = q->ch = 1; q->ox = -.5f; grid(q, m + g, w, 1, w, 8); break; }     /* walls have their own table */
            q->cw = (float)lm.cw; q->ch = (float)lm.ch; q->ox = (float)(lm.px + (int)(L32(m,par) - lm.buf) + left); q->oy = q->y - (float)lm.top + (float)lm.py; i->lit = 1; break;    /* lit by the light map: the table is its line of brightness */
        case 4: { int cw = (int)L32(m,par), ch = (int)L32(m,par+4), str = (int)L32(m,par+8); u32 g = L32(m,par+12); if (cw <= 0 || ch <= 0) break; q->cw = (float)cw; q->ch = (float)ch; q->ox = (float)left; q->oy = (float)top; grid(q, m + g, (left + w)/cw + 2, (top + h)/ch + 2, str, 1); } break;
        case 5: { u32 g = L32(m,par+4); count("type 5", L32(m,par), 0, 0); q->cw = 32; q->ch = 1; q->ox = (float)left; grid(q, m + g, (left + w)/32 + 2, 1, 1, 1); } break;
        default: count("unknown sprite type", t, L32(m,par), L32(m,par+4));
    }
    between(i, a, t, m[f+0x10], (float)x, (float)y, left, top);
    if (a->key == TITLE && !inworld) { title_sides(L16(m,p+8)); titled = g_ext != 0; }
}

/* ---- the hooks */
/* While the world is drawn its view is xl wider to the left; the library's own 800 pixels stay as they were. */
#define SHIFT(o) int _s = inworld && g_ext; u16 _x = L16(m, p + (o)); if (_s) W16(m, p + (o), (u16)(_x - xl));
#define UNSHIFT(o) if (_s) W16(m, p + (o), _x);
#define LINE(o) if (inworld && g_ext && t == 7) { u32 q = L32(m, p+0x14); if (L32(m, q) - (u32)((o) > 0 ? -(o) : 0) + 4096 - lm.buf <= 8192) W32(m, q, L32(m, q) + (u32)(o)); }
static int zof(u8 *m, u32 z, u32 proc) { int v = L16(m, z); return v ? v : (int)L32(m, proc); }
static int is_pointer(u32 ret) { return ret == 0x403d1f || ret == 0x403d7a || ret == 0x404178 || ret == 0x404462; }     /* where the game (1.2.18) draws the mouse pointer */
W(10001470) { u32 p = c->ecx, t = L32(m,p+0x10); if (st()) count("sprite type, caller", t, L32(m,c->esp), 0);
    if (wants(c->edx)) { if (!L16(m,p+8)) count("sprite without z", 0, 0, 0); draw_sprite(m, p); }
    else if (is_pointer(L32(m,c->esp))) { u32 f = frame_of(m, p); art *a = sprite(m, f, L32(m,p+0x18)); scene_lock(); ptr.n = 0; ptr.on = 2; if (st()) fprintf(stderr, "pointer at %d %d, frame left %d top %d size %d %d\n", (s16)L16(m,p+6), (s16)L16(m,p+10), L16(m,f+8), L16(m,f+4), L16(m,f+10)-L16(m,f+8), L16(m,f+6)-L16(m,f+4)); if (a) { quad q = {.x = L16(m,f+8), .y = L16(m,f+4), .w = a->w, .h = a->h, .a = 1, .lx = 1}; from(&q, a); ptr.q[ptr.n++] = q; } scene_unlock(); }
    LINE(-xl) SHIFT(6) f_10001470_orig(c, m); UNSHIFT(6) LINE(xl) }
W(10001510) { count("stencil", L32(m,c->ecx+0x10), L32(m,c->esp), 0); f_10001510_orig(c, m); }
W(10001410) { u32 p = c->ecx; if (wants(c->edx)) { item *i = add(zof(m, p+10, c->edx), P_OVER, (s16)L16(m,p+2), (s16)L16(m,p+6), (s16)L16(m,p+4), (s16)L16(m,p)); u32 k = rgba(L16(m,p+8)); i->q.mode = M_SOLID; i->q.r = (float)(k & 255)/255; i->q.g = (float)(k >> 8 & 255)/255; i->q.b = (float)(k >> 16 & 255)/255; } f_10001410_orig(c, m); }
W(10012900) { u32 p = c->ecx; if (wants(c->edx)) { float a = (float)L16(m,p+12)/32; item *i = add(zof(m, p+10, c->edx), P_OVER, (s16)L16(m,p+2), (s16)L16(m,p+6), (s16)L16(m,p+4), (s16)L16(m,p)); u32 k = rgba(L16(m,p+8)); i->q.mode = M_SOLID; i->q.r = (float)(k & 255)*a/255; i->q.g = (float)(k >> 8 & 255)*a/255; i->q.b = (float)(k >> 16 & 255)*a/255; i->q.a = a; } f_10012900_orig(c, m); }
static void copy(u8 *m, u32 p, u32 proc, int alpha) {
    int h = L16(m,p), w = L16(m,p+4); u32 s = L32(m,p+8), pitch = L16(m,p+14); item *i = add(zof(m, p+12, proc), P_OVER, (s16)L16(m,p+2), (s16)L16(m,p+6), (float)w, (float)h); u32 *d = bitmap(&i->q, w, h); if (!d) { S[rec].n--; return; }
    u32 ap = alpha ? L32(m,p+0x10) : 0, as = alpha ? L32(m,p+0x14) : 0;
    for (int y = 0; y < h; y++, s += pitch, ap += as) for (int x = 0; x < w; x++) { u32 v = rgba(L16(m, s + (u32)x*2)), a = 32; if (alpha) { u32 k = L8(m, ap + (u32)x); a = k > 32 ? 0 : 32 - k; } 
        *d++ = a == 32 ? v | 255u << 24 : (v & 255)*a/32 | (v >> 8 & 255)*a/32 << 8 | (v >> 16 & 255)*a/32 << 16 | 255*a/32 << 24; }
    if (titled && !alpha && w == 800 && h == FOGH && i->q.x == 0 && i->q.y == FOG) { titled = 2; title_fog(i->z, d - w*h); }
}
W(10004aa0) { if (st()) count("copy", L32(m,c->ecx), L32(m,c->ecx+4), L32(m,c->esp)); if (wants(c->edx)) copy(m, c->ecx, c->edx, 0); f_10004aa0_orig(c, m); }
W(10011950) { if (st()) count("copy_alpha", L32(m,c->ecx), L32(m,c->ecx+4), L32(m,c->esp)); if (wants(c->edx)) copy(m, c->ecx, c->edx, 1); f_10011950_orig(c, m); }
W(10012930) { u32 p = c->ecx; int w = (int)L32(m,p+6), h = (int)L32(m,p+10), cw = (int)L32(m,p+0x1a), ch = (int)L32(m,p+0x1e); u32 g = L32(m,p+2);
    if (wants(c->edx)) lm = (typeof(lm)){g, L32(m,p+0x22), (s16)L16(m,p), (int)L32(m,p+14), (int)L32(m,p+18), cw, ch, (int)L32(m,p+0x16), w/cw + 3, h/ch + 3};
    if (inworld && g_ext) { W32(m, p+2, g + (u32)(xl/cw)); W32(m, p+6, (u32)(w - xl - xr)); W32(m, p+10, (u32)(h - down)); } f_10012930_orig(c, m); if (inworld && g_ext) { W32(m, p+2, g); W32(m, p+6, (u32)w); W32(m, p+10, (u32)h); } }
W(10011940) { f_10011940_orig(c, m); }
/* ---- the wide screen: the bar at the bottom is taken apart, its ends go to the edges and the gaps are filled with its own ornaments; what lies on the bar or opens from it goes along */
float g_vis = 0; static float mshift;           /* mshift: how far the thing under the mouse has been moved */
typedef struct { float c[4], d, x; int solid; } hit; static hit hit_[512]; static int nhit;     /* places on the screen, front ones last; x: the game's x for all of it, if not negative; solid: above this line only the round ends count */
static struct { float l, r, xl, xr; int solid; int on; } bar;      /* where it is cut; a place on either side of the middle without a button; its upper edge */
static void part(const item *b, float at, float x0, float x1) { item *i = add(b->z, b->pipe, 0, 0, 0, 0); int o = i->order; *i = *b; i->order = o; i->q.x = at; i->clip[0] = x0; i->clip[2] = x1; }
/* the buttons that open above the bar: a disc, or its ring */
static int is_round(const item *i) { return i->q.w == i->q.h && i->q.w >= 48 && i->q.w <= 54 && i->clip[2] - i->clip[0] >= 54 && i->clip[2] - i->clip[0] <= 66; }
static void moveit(item *i, float d) { i->moved = d; i->q.x += d; i->clip[0] += d; i->clip[2] += d; i->dx = 0; }
/* The two big panels, inventory (right) and samurai (left): each with all that is drawn right after it and lies within it. */
_Atomic int g_panels; static float menu_at[16][2]; static int menu_n;
/* a menu's button above or below a place, for the controller: 0 if this is not a menu (two buttons or more under each other) */
int menu_step(float *x, float *y, int d) {
    int menu = 0, best = -1; float near = 1e9f; scene_lock();
    for (int k = 0; k < menu_n; k++) for (int j = 0; j < k; j++) if (fabsf(menu_at[k][0] - menu_at[j][0]) < 4 && fabsf(menu_at[k][1] - menu_at[j][1]) > 20) menu = 1;
    for (int k = 0; k < menu_n; k++) { float e = (menu_at[k][1] - *y)*(float)d; if (e > 6 && e < near) near = e, best = k; }
    if (menu && best >= 0) { *x = menu_at[best][0]; *y = menu_at[best][1]; } scene_unlock(); return menu; }
static int panel[2]; static float away[2], was_away[2];       /* which are open; how far each pushes the square buttons at its side away from the edge */
static float vl, vr;                             /* where the game sees the world: vl..vr */
static int by_z(const void *a, const void *b);
/* the small square buttons at the sides, above the bar: -1 left, 1 right */
static int side(const item *i) { const quad *q = &i->q; const float *c = i->clip; return q->w > 23 && q->w < 28 && q->h > 23 && q->h < 28 && c[0] == q->x && c[2] == q->x + q->w && q->y > 300 && c[1] < 480 ? q->x < 47 ? -1 : q->x > 727 ? 1 : 0 : 0; }
static void panels(scene *s, float e) {
    static float last[2]; float now[2] = {0, 0}, lag[2] = {0, 0};      /* how far each is open, now and one tick ago */
    int in = -1; float l = 0, r = 0; panel[0] = panel[1] = 0; away[0] = away[1] = 0;      /* l..r: the panel's own place, also while it slides in or out (at x -400 to 0, or 800 to 400) */
    for (int k = 0; k < s->n; k++) { item *i = &s->it[k]; quad *q = &i->q; if (i->world) continue; float *c = i->clip;
        if (q->mode == M_ART && q->w == 400 && q->h > 500 && q->y == 0 && ((q->x > -400 && q->x <= 0) || (q->x >= 400 && q->x < 800))) { in = q->x > 0; panel[in] = 1; l = SDL_max(q->x, 0); r = SDL_min(q->x + 400, 800); away[in] = SDL_max(away[in], SDL_max(r - l - 12, 0)); float o = last[in]; now[in] = r - l; lag[in] = fabsf(now[in] - o) <= 200 ? (now[in] - o)*(in ? 1 : -1) : 0; }
        else if (in >= 0 && (c[0] < l || c[2] > r || c[3] > 525 || side(i))) in = -1;
        if (in >= 0) { moveit(i, in ? e : -e); i->dx = lag[in]; i->panel = (u8)(1 + in); } }
    for (int k = 0; k < 2; k++) { last[k] = now[k]; }
}
static void widen(scene *s) {
    bar.on = 0; if (!g_ext || !s->world) return; float e = g_vis; int n = s->n, b = -1; const float *tip = 0;
    for (int k = 0; k < n; k++) { item *i = &s->it[k]; quad *q = &i->q; if (i->world) continue;
        if (q->mode == M_SOLID && q->a < 1 && q->x <= 0 && q->w >= 800 && q->h >= 600) { q->x = i->clip[0] = (float)-g_ext; q->w = (float)(800 + 2*g_ext); i->clip[2] = (float)(800 + g_ext); }      /* dimmed behind a question */
        if (q->mode == M_ART && q->x == 0 && q->w == 800 && q->y + q->h == 600 && q->h > 95 && q->h < 125) b = k; }
    if (b < 0 || e < 1) return;
    panels(s, e);
    item B = s->it[b]; int daimyo = B.q.h < 103; bar = (typeof(bar)){daimyo ? 246 : 343, daimyo ? 477 : 459, daimyo ? 256 : 345, daimyo ? 470 : 458, daimyo ? 512 : 497, 1};
    float tipc[4];
    for (int k = 0; k < n; k++) { item *i = &s->it[k]; quad *q = &i->q; if (i->world || k == b || i->moved != 0) continue; float *c = i->clip, mid = q->x + q->w/2, d = 0;
        if (q->mode == M_SOLID && q->a > .5f && q->a < 1 && q->w < 700) { memcpy(tipc, c, 16); tip = tipc; }           /* a name beside the mouse: this and what follows with the same limits */
        if (tip && !memcmp(tip, c, 16)) { d = mshift; i->tip = 1; }
        else if (c[1] >= 480) d = mid < bar.l ? -e : mid > bar.r ? e : 0;
        else if (is_round(i) && q->y > 200) d = mid < 300 ? -e : mid > 500 ? e : 0;     /* round buttons above the bar */
        else if (side(i)) { int k = side(i) > 0; d = (k ? 1.f : -1.f)*(e > 40 ? e - away[k] : e); if (d != 0) { moveit(i, d); if (e > 40) i->dx = (k ? 1.f : -1.f)*(away[k] - was_away[k]); } continue; }        /* square ones at the sides, or beside the panel there */
        if (d != 0) moveit(i, d); }
    memcpy(was_away, away, sizeof away);
    s->it[b].clip[2] = 0;       /* the bar itself: not drawn, these are instead */
    part(&B, -e, -e, bar.l - e); part(&B, 0, bar.l, bar.r); part(&B, e, bar.r + e, 800 + e);
    for (int k = 0; k < 2; k++) { float a = k ? bar.r : bar.l - e, z = a + e;
        if (daimyo) { float m = (a + z)/2, w = 32.4f; int t = (int)(e/2/w + .5f) + 1; for (int j = -t; j <= t; j++) { float u = m + ((float)j - .5f)*w, x0 = SDL_max(u, a), x1 = SDL_min(u + w, z); if (x1 > x0) part(&B, u - 360.2f, x0, x1); } }
        else { float m = (a + z)/2; part(&B, a - 460, a, m); part(&B, z - 621, m, z); if (e < 40) continue;      /* the frame of the bottles, without them */
            float x = a + 6.5f, w = e - 14.5f, y = B.q.y + B.q.h - 60.5f, h = 38, sc = B.q.scale; part(&B, 0, x, x + w); quad *q = &s->it[s->n - 1].q; q->x = x; q->y = y; q->w = w; q->h = h; q->sx += 131*sc; q->sy += (B.q.h - 65)*sc; q->sw = 36*sc; q->sh = 50*sc; s->it[s->n - 1].clip[1] = y; s->it[s->n - 1].clip[3] = y + h; } }
}
static float wview[2] = {0, 800};
static struct { int x, y, wide; } was[64]; static unsigned nwas;     /* the last places of the mouse: as told to the game, and on the wide screen */
static void hits(scene *s) {        /* sorted: front ones last */
    nhit = 0; wview[0] = 0; wview[1] = 800; if (!s->world || g_vis < 1) return; float e = g_vis; wview[0] = vl; wview[1] = vr;
    for (int k = 0; k < s->n && nhit < 512; k++) { item *i = &s->it[k]; quad *q = &i->q; float *c = i->clip; if (i->world || i->tip || (q->w >= 800 && q->mode == M_SOLID) || c[2] <= c[0] || c[3] <= 0 || (c[1] == 5 && c[3] == 87)) continue;        /* nor what is said at the top */
        hit h = {{SDL_max(c[0], q->x), SDL_max(c[1], q->y), SDL_min(c[2], q->x + q->w), SDL_min(c[3], q->y + q->h)}, 0, -1, 0};
        if (bar.on && c[1] >= 480) { float m = (h.c[0] + h.c[2])/2; if (m < bar.l - e) h.d = -e; else if (m > bar.r + e) h.d = e; else if (m < bar.l) h.x = bar.xl; else if (m > bar.r) h.x = bar.xr; if (q->w == 800) h.solid = bar.solid; }
        else if (bar.on && i->moved) h.d = i->moved;
        hit_[nhit++] = h; }
}
int scene_mouse(float x, float y) { scene_lock(); float r = x; mshift = 0; int k;
    for (k = nhit; k--;) { hit *h = &hit_[k]; if (x < h->c[0] || x >= h->c[2] || y < h->c[1] || y >= h->c[3]) continue; if (h->solid && y < (float)h->solid && (h->d == 0 || (h->d < 0 && x - h->d > 118) || (h->d > 0 && x - h->d < 682))) continue;
        if (h->x >= 0) r = h->x; else r = x - h->d; mshift = x - r; break; }
    if (k < 0) { r = wview[1] > wview[0] ? SDL_clamp(x, wview[0], wview[1] - 1) : wview[0]; mshift = x - r; }        /* the world: the game takes no mouse beside its own picture, or where it thinks a panel is; between both panels it takes none at all: the bare edge of one */
    int g = (int)floorf(r); was[nwas++ & 63] = (typeof(was[0])){g, (int)y, (int)x}; scene_unlock(); return g; }
/* (result, place on the screen) -> place in the world */
W(004ac200) { u32 p = L32(m, c->esp + 8), old = L32(m, p); int x = (int)old, y = (int)L32(m, p + 4); scene_lock(); for (unsigned k = 0; k < 64 && k < nwas; k++) if (was[(nwas - 1 - k) & 63].x == x && was[(nwas - 1 - k) & 63].y == y) { x = was[(nwas - 1 - k) & 63].wide; break; } scene_unlock();
    if (g_ext) W32(m, p, (u32)x); f_004ac200_orig(c, m); W32(m, p, old); }
static int by_z(const void *a, const void *b) { const item *x = a, *y = b; return x->z != y->z ? y->z - x->z : x->order - y->order; }
/* "Game saved": the game goes back to play without a word. Shown for two seconds and a half, over everything, near the top in the middle of what a panel leaves free. */
static void word(const u8 *px, int w, int h, float cr, float cg, float cb, float a) {
    float x = (float)(int)((vl > 0) == (vr < 800) ? 400 : vl > 0 ? 600 : 200) - (float)(w/4), y = 104; item *i = add(-1000, P_OVER, x, y, (float)w/2, (float)h/2); quad *q = &i->q; u32 *d = bitmap(q, w, h); if (!d) { S[rec].n--; return; }
    i->clip[0] = x; i->clip[1] = y; i->clip[2] = x + (float)w/2; i->clip[3] = y + (float)h/2; i->tip = 1;      /* tip: the mouse goes through it */
    for (int v = 0; v < h; v++) for (int u = 0; u < w; u++) { int o = px[v*w + u], sh = 0; for (int b = -3; b <= 3; b++) for (int e = -3; e <= 3; e++) if (b*b + e*e <= 10 && v + b >= 0 && v + b < h && u + e >= 0 && u + e < w && px[(v + b)*w + u + e] > sh) sh = px[(v + b)*w + u + e];      /* a dark rim, to be read on any ground */
        float k = (float)o/255, A = k + (1 - k)*(float)sh/255*.8f; *d++ = (u32)(255*k*cr) | (u32)(255*k*cg) << 8 | (u32)(255*k*cb) << 16 | (u32)(255*A) << 24; }
    q->a = a;
}
static void say_saved(void) {
    extern _Atomic int g_saved; static int what; static u64 since; u64 t = SDL_GetTicks(); int n = g_saved; if (n) { g_saved = 0; what = n; since = t; } if (!what || !S[rec].world) return;
    float s = (float)(t - since)/1000, a = SDL_min(1, SDL_min(s*6 + .3f, (2.5f - s)*2.5f)); if (a <= 0) { what = 0; return; }
    if (what == 1) word(saved_px, saved_w, saved_h, 1, .84f, .5f, a); else word(unsaved_px, unsaved_w, unsaved_h, 1, .45f, .35f, a); }
W(100011f0) { u32 p = c->ecx, ret = L32(m,c->esp); if (st()) count("process", ret, 0, 0); f_100011f0_orig(c, m);
    if (ret != 0x68001b) return; extern char g_go[]; extern void go(u8 *); if (g_go[0]) go(m); extern int g_heal; extern void heal(u8 *); if (g_heal) heal(m); if (p != mainproc) { mainproc = p; lm.g = 0; clear(&S[rec]); return; }
    scene *s = &S[rec]; if (lm.g) { quad g = {0}; grid(&g, m + lm.g, lm.w, lm.h, lm.str, 1); for (int k = 0; k < s->n; k++) if (s->it[k].lit) { quad *q = &s->it[k].q; q->lx = g.lx; q->ly = g.ly; q->lw = g.lw; q->lh = g.lh; pose *p = s->it[k].pose ? &s->ps[s->it[k].pose - 1] : 0; for (int j = 0; p && j < 4; j++) { quad *o = &p->q[j]; o->lx = g.lx; o->ly = g.ly; o->lw = g.lw; o->lh = g.lh; if (j < 2) { o->ox = p->now.ox + o->x - p->now.x; o->oy = p->now.oy + o->y - p->now.y; } } } lm.g = 0; }
    if (titled == 1) title_fog(32766, title_low); titled = 0;
    qsort(s->it, (size_t)s->n, sizeof *s->it, by_z); widen(s); say_saved(); qsort(s->it, (size_t)s->n, sizeof *s->it, by_z); s->when = SDL_GetTicksNS();
    { extern int g_items; if (g_items) { g_items--; fprintf(stderr, "view %g..%g panels %d %d open %d\n", vl, vr, panel[0], panel[1], g_panels); for (int k = 0; k < s->n; k++) { item *i = &s->it[k]; quad *q = &i->q; if (!i->world) fprintf(stderr, "item z %d pipe %d mode %g at %g %g size %g %g opacity %.2f colour %.2f %.2f %.2f clip %g %g %g %g scale %g src %g %g %g\n", i->z, i->pipe, q->mode, q->x, q->y, q->w, q->h, q->a, q->r, q->g, q->b, i->clip[0], i->clip[1], i->clip[2], i->clip[3], q->scale, q->layer, q->sx, q->sy); } } }
    { int open = 0, nb = 0; float by[16][2]; for (int k = 0; k < s->n; k++) { item *i = &s->it[k]; quad *q = &i->q; if (i->world || i->tip || q->mode == M_SHADOW) continue;       /* a panel, menu or question: something large above the bar; the menu's buttons are 269 x 39 */
        if (q->mode == M_SOLID) { if (q->a < 1 && q->w >= 800 && q->h >= 600) open = 1; continue; }
        if (i->clip[2] - i->clip[0] >= 100 && q->w >= 150 && q->w <= 330 && q->h >= 28 && q->h <= 60 && q->y < 450 && nb < 16) { by[nb][0] = q->x + q->w/2; by[nb++][1] = q->y + q->h/2; }
        open |= q->w >= 200 && q->h >= 30 && q->y < 450 && q->y + q->h > 40 && i->clip[2] - i->clip[0] >= 100 && i->clip[3] - i->clip[1] >= 30; } g_panels = open; scene_lock(); menu_n = nb; memcpy(menu_at, by, sizeof by); scene_unlock(); }
    scene_lock(); hits(s); pworld = s->world; int t = done; done = rec; rec = t; ready = 1; scene_unlock(); clear(&S[rec]);
    if (!pmap) pmap = calloc(8192, sizeof *pmap); memset(pmap, 0, 8192*sizeof *pmap); for (int k = 0; k < npl[cur] && k < 6000; k++) { u32 h = HASH(pl[cur][k].id); while (pmap[h].id) h = (h + 1) & 8191; pmap[h].id = pl[cur][k].id; pmap[h].k = k; }
    pcx = camx; pcy = camy; cur = !cur; npl[cur] = 0; step++;
}
int scene_publish(void) { int r = ready ? 1 + pworld : 0; ready = 0; if (r) { scene_lock(); fresh = 1; if (ptr.on) ptr.on--; scene_unlock(); } return r; }
scene *scene_take(void) { if (!fresh) return 0; fresh = 0; int t = show; show = done; done = t; return &S[show]; }

/* The view of the world: (surface, rectangle in world pixels, ...). The original stops where the panel begins; beside the panel the wide picture goes down to the edge. */
W(0043e950) { u32 r = L32(m, c->esp + 8), o[4]; for (u32 k = 0; k < 4; k++) o[k] = L32(m, r + 4*k); scene *s = &S[rec]; int left = 0, right = 800; if (g_ext) { u32 q = L32(m, c->esp + 4); left = SDL_clamp((int)L32(m, q + 0x18), 0, 800); right = SDL_clamp((int)L32(m, q + 0x20), left, 800); }
    vl = (float)left; vr = (float)right;
    xl = (g_ext + left + 31)/32*32; xr = g_ext ? 2*g_ext + 800 - (right - left) - xl : 0;        /* always as wide in all: the light has a cell per 32 pixels */
    camx = (float)(s32)o[0] - (float)left; camy = (float)(s32)o[1]; s->world = 1; if (pworld) { s->camdx = camx - pcx; s->camdy = camy - pcy; if (fabsf(s->camdx) > 200 || fabsf(s->camdy) > 200) s->camdx = s->camdy = 0, pworld = 0; }
    W32(m, r, o[0] - (u32)xl); W32(m, r + 8, o[2] + (u32)xr); down = g_ext && o[3] - o[1] > 480 && o[3] - o[1] < 600 ? 600 - (int)(o[3] - o[1]) : 0; W32(m, r + 12, o[3] + (u32)down); inworld = 1; f_0043e950_orig(c, m); inworld = 0; W32(m, r, o[0]); W32(m, r + 8, o[2]); W32(m, r + 12, o[3]); }
/* The things standing in the world, in the game's order: kept in cells of 800 x 600, of which the original always takes two by two; the wider view needs up to three across.
   A cell starts with a list {-, next, -, order, thing}; a thing across several cells is in each list. */
static void thing(CPU *c, u8 *m, u32 o) { if (!(L32(m, o + 0x3c) & 0x100)) return; c->ecx = o; guest_call(L32(m, L32(m, o) + 0x1c), 0, 0); }
static s32 cell(s32 v, s32 size) { s32 r = v % size; return v - (r < 0 ? r + size : r); }
W(0041c9e0) { u32 g = c->ecx, w = L32(m, g + 0x14), a[2], n = 0, at[32]; CPU keep = *c; c->ecx = w; guest_call(0x43ea80, 0, a);
    s32 x0 = (s32)L32(m, w + 0x1f8), y0 = (s32)L32(m, w + 0x1fc), x1 = (s32)L32(m, w + 0x200), gx = (s32)L32(m, g + 0x1c), gy = (s32)L32(m, g + 0x20), ex = (s32)L32(m, g + 0x24), ey = (s32)L32(m, g + 0x28); if (x1 < x0 + 801) x1 = x0 + 801;
    for (s32 x = cell(x0, 800); x < x1; x += 800) for (s32 k = 0, y = cell(y0, 600); k < 2; k++, y += 600) if (x >= gx && x < ex && y >= gy && y < ey && n < 32) at[n++] = L32(m, L32(m, g + 0x40) + 12*(u32)((x - gx)/800 + (y - gy)/600*(s32)L32(m, g + 0x2c)));
    for (;;) { int b = -1; s32 z = 0; for (u32 k = 0; k < n; k++) if (at[k]) { s32 v = (s32)L32(m, at[k] + 12); if (b < 0 || v < z) b = (int)k, z = v; else if (v == z) at[k] = L32(m, at[k] + 4); }
        if (b < 0) break; thing(c, m, L32(m, at[b] + 16)); at[b] = L32(m, at[b] + 4); }
    for (u32 k = 0; k < 5; k++) for (u32 q = L32(m, g + 0x48 + 12*k); q; q = L32(m, q + 4)) thing(c, m, L32(m, q + 12));
    u32 ti = c->ti; keep.ti = ti; c->ebx = keep.ebx; c->ebp = keep.ebp; c->esi = keep.esi; c->edi = keep.edi; c->esp = keep.esp + 4; }
/* Things that may move by themselves: (object, its place in the world, ...). Everything else moves only with the view. */
static void moved(u32 id, u32 at) { objdx = objdy = 0; if (!inworld) return; float x = (float)(s32)L32(g_mem, at), y = (float)(s32)L32(g_mem, at + 4); int k = cur;
    if (npl[k] == cappl[k]) pl[k] = realloc(pl[k], (size_t)(cappl[k] = cappl[k] ? cappl[k]*2 : 1024)*sizeof(place)); pl[k][npl[k]++] = (place){id, x, y};
    if (pworld) for (u32 h = HASH(id); pmap[h].id; h = (h + 1) & 8191) if (pmap[h].id == id) { place *o = &pl[!cur][pmap[h].k]; float dx = o->x - x, dy = o->y - y; if (dx*dx + dy*dy < 90*90) objdx = dx, objdy = dy; return; } }
#define OBJ(x) W(x) { moved(L32(m,c->esp+4), L32(m,c->esp+8)); figure = inworld ? L32(m,c->esp+4) : 0; f_##x##_orig(c, m); objdx = objdy = 0; figure = 0; }
OBJ(0042c170) OBJ(00401e30)
/* What flies, burns or falls: (its pictures, its place on the screen, ...). The pictures belong to the one thing. */
#define EFF(x) W(x) { u32 o = thing_; if (inworld) thing_ = L32(m,c->esp+4); f_##x##_orig(c, m); thing_ = o; }
EFF(00402790) EFF(00402800) EFF(00401840) EFF(00401f60) EFF(005caa10)
