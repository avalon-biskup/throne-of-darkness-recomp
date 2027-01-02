/* The poses between two drawings of a figure. Every solid part of one drawing looks for its place in the other, coarse to fine, each block trying its neighbours' answers too, which keeps the field smooth;
   the empty parts follow their neighbours. Both drawings are then bent along their own field to the moment wanted and mixed, so that no part can vanish on the way. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "morph.h"
#ifndef LAM
#define LAM 60
#define PULL 4
#define CAP 6
#endif
typedef struct { int w, h; float *p; } img;          /* 4 numbers per pixel */
typedef struct { float x, y; } vec;
static const float *at(const img *i, int x, int y) { static const float none[4]; return x < 0 || y < 0 || x >= i->w || y >= i->h ? none : i->p + 4*(y*i->w + x); }
static img half(const img *a) { img b = {(a->w + 1)/2, (a->h + 1)/2, 0}; b.p = malloc((size_t)(b.w*b.h)*16);
    for (int y = 0; y < b.h; y++) for (int x = 0; x < b.w; x++) for (int c = 0; c < 4; c++) b.p[4*(y*b.w + x) + c] = (at(a, 2*x, 2*y)[c] + at(a, 2*x + 1, 2*y)[c] + at(a, 2*x, 2*y + 1)[c] + at(a, 2*x + 1, 2*y + 1)[c])/4; return b; }
static void linear(const img *a, float x, float y, float *o) { int u = (int)floorf(x), v = (int)floorf(y); float f = x - (float)u, g = y - (float)v; const float *p = at(a, u, v), *q = at(a, u + 1, v), *r = at(a, u, v + 1), *s = at(a, u + 1, v + 1);
    for (int c = 0; c < 4; c++) o[c] = (p[c]*(1 - f) + q[c]*f)*(1 - g) + (r[c]*(1 - f) + s[c]*f)*g; }
/* sharper than linear, so that the poses between do not look softer than the drawn ones */
static void cubic(const img *a, float x, float y, float *o) { int u = (int)floorf(x), v = (int)floorf(y); float f = x - (float)u, g = y - (float)v, wx[4], wy[4];
    if (f < .01f && g < .01f) { memcpy(o, at(a, u, v), 16); return; }
    #define CR(w, t) w[0] = t*(-.5f + t*(1 - .5f*t)), w[1] = 1 + t*t*(1.5f*t - 2.5f), w[2] = t*(.5f + t*(2 - 1.5f*t)), w[3] = t*t*(.5f*t - .5f)
    CR(wx, f); CR(wy, g); for (int c = 0; c < 4; c++) o[c] = 0;
    for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) { const float *p = at(a, u + i - 1, v + j - 1); float w = wx[i]*wy[j]; for (int c = 0; c < 4; c++) o[c] += w*p[c]; }
    o[3] = fminf(fmaxf(o[3], 0), 255); for (int c = 0; c < 3; c++) o[c] = fminf(fmaxf(o[c], 0), o[3]); }
enum { STEP = 4, R = 4 };
typedef struct { int w, h; vec *v; float *solid; } field;
/* how badly the surroundings of a place in a fit b, moved by v; only what is solid in a counts */
static float cost(const img *a, const img *b, int x, int y, vec v, float stop) { float s = 0;
    for (int j = -R; j <= R; j += 2) { for (int i = -R; i <= R; i += 2) { const float *p = at(a, x + i, y + j); if (p[3] < 8) continue; float q[4]; linear(b, (float)(x + i) + v.x, (float)(y + j) + v.y, q); s += (fabsf(p[0] - q[0]) + fabsf(p[1] - q[1]) + fabsf(p[2] - q[2]) + fabsf(p[3] - q[3]))*p[3]/255; }
        if (s > stop) return 1e9f; }
    return s; }
static float rough(const field *f, int x, int y, vec v) { float s = 0; static const int d[4][2] = {{-1,0},{1,0},{0,-1},{0,1}};
    for (int k = 0; k < 4; k++) { int i = x + d[k][0], j = y + d[k][1]; if (i < 0 || j < 0 || i >= f->w || j >= f->h || f->solid[j*f->w + i] <= 0) continue; float e = fabsf(f->v[j*f->w + i].x - v.x) + fabsf(f->v[j*f->w + i].y - v.y); s += fminf(e, CAP); } return s; }
static void search(const img *a, const img *b, field *f, int first) {
    for (int pass = 0; pass < 4; pass++) for (int n = 0; n < f->w*f->h; n++) { int k = pass & 1 ? f->w*f->h - 1 - n : n, x = k%f->w, y = k/f->w, px = x*STEP, py = y*STEP; if (f->solid[k] <= 0) continue;
        vec v = f->v[k]; float best = cost(a, b, px, py, v, 1e9f) + LAM*rough(f, x, y, v) + PULL*(fabsf(v.x) + fabsf(v.y));
        #define TRY(X, Y) { vec t = {X, Y}; if (fabsf(t.x - v.x) + fabsf(t.y - v.y) > .01f) { float e = LAM*rough(f, x, y, t) + PULL*(fabsf(t.x) + fabsf(t.y)); if (e < best) { e += cost(a, b, px, py, t, best - e); if (e < best) best = e, v = t; } } }
        if (!pass) TRY(0, 0)
        for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) if (x + i >= 0 && y + j >= 0 && x + i < f->w && y + j < f->h && f->solid[k + j*f->w + i] > 0) TRY(f->v[k + j*f->w + i].x, f->v[k + j*f->w + i].y)
        if (first && !pass) { int r = 9; for (int j = -r; j <= r; j++) for (int i = -r; i <= r; i++) TRY((float)i, (float)j) }
        for (float s = pass < 2 ? 1 : .5f; s >= .5f; s /= 2) { vec o = v; for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) TRY(o.x + (float)i*s, o.y + (float)j*s) }
        f->v[k] = v; }
}
/* the empty blocks take the mean of their neighbours, outward; then all is smoothed a little */
static void spread(field *f) { int n = f->w*f->h; char *set = calloc((size_t)n, 2); vec *o = malloc((size_t)n*sizeof(vec)); for (int k = 0; k < n; k++) set[k] = f->solid[k] > 0;
    for (int again = 1; again;) { again = 0; memcpy(set + n, set, (size_t)n); for (int k = 0; k < n; k++) if (!set[k]) { int x = k%f->w, y = k/f->w, c = 0; vec s = {0, 0}; for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) if (x + i >= 0 && y + j >= 0 && x + i < f->w && y + j < f->h && set[n + k + j*f->w + i]) { s.x += f->v[k + j*f->w + i].x; s.y += f->v[k + j*f->w + i].y; c++; }
        if (c) { f->v[k] = (vec){s.x/(float)c, s.y/(float)c}; set[k] = 1; again = 1; } } }
    memcpy(o, f->v, (size_t)n*sizeof(vec)); for (int k = 0; k < n; k++) { int x = k%f->w, y = k/f->w; float c = 0; vec s = {0, 0}; for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) if (x + i >= 0 && y + j >= 0 && x + i < f->w && y + j < f->h) { float w = (float)((2 - abs(i))*(2 - abs(j))); s.x += w*o[k + j*f->w + i].x; s.y += w*o[k + j*f->w + i].y; c += w; } f->v[k] = (vec){s.x/c, s.y/c}; }
    free(set); free(o); }
static vec flow(const field *f, float x, float y) { x = fminf(fmaxf(x/STEP, 0), (float)f->w - 1.001f); y = fminf(fmaxf(y/STEP, 0), (float)f->h - 1.001f); int u = (int)x, v = (int)y; float a = x - (float)u, b = y - (float)v; const vec *p = f->v + v*f->w + u, *q = p + (v + 1 < f->h ? f->w : 0); int o = u + 1 < f->w;
    return (vec){(p[0].x*(1 - a) + p[o].x*a)*(1 - b) + (q[0].x*(1 - a) + q[o].x*a)*b, (p[0].y*(1 - a) + p[o].y*a)*(1 - b) + (q[0].y*(1 - a) + q[o].y*a)*b}; }
static field fit(const img *A, const img *B, int levels) { field f = {0};
    for (int l = levels - 1; l >= 0; l--) { const img *a = &A[l]; field g = {(a->w + STEP - 1)/STEP + 1, (a->h + STEP - 1)/STEP + 1, 0, 0}; size_t n = (size_t)(g.w*g.h); g.v = calloc(n, sizeof(vec)); g.solid = calloc(n, sizeof(float));
        for (int y = 0; y < g.h; y++) for (int x = 0; x < g.w; x++) { float s = 0; for (int j = -2; j <= 2; j++) for (int i = -2; i <= 2; i++) s += at(a, x*STEP + i, y*STEP + j)[3]; g.solid[y*g.w + x] = s > 128 ? 1 : 0; if (f.v) { vec v = flow(&f, (float)(x*STEP)/2, (float)(y*STEP)/2); g.v[y*g.w + x] = (vec){roundf(v.x*4)/2, roundf(v.y*4)/2}; } }
        free(f.v); free(f.solid); f = g; search(a, &B[l], &f, l == levels - 1); spread(&f); }
    return f; }
/* what of a comes to p when everything has gone the part t of its way */
static void bent(const img *a, const field *f, float x, float y, float t, float *o) { float u = x, v = y; for (int k = 0; k < 4; k++) { vec d = flow(f, u, v); u += .7f*(x - t*d.x - u); v += .7f*(y - t*d.y - v); } cubic(a, u, v, o); }
float morph(const unsigned *a, const unsigned *b, int w, int h, int n, unsigned **out, float limit, int fire) {
    enum { LV = 3 }; img A[LV], B[LV]; const unsigned *src[2] = {a, b}; img *pyr[2] = {A, B};
    int glow = 1; for (int k = 0; k < w*h && glow; k++) glow = !((a[k] | b[k]) >> 24);
    for (int s = 0; s < 2; s++) { img *i = pyr[s]; i[0] = (img){w, h, malloc((size_t)(w*h)*16)}; for (int k = 0; k < w*h; k++) for (int c = 0; c < 4; c++) i[0].p[4*k + c] = (float)(src[s][k] >> 8*c & 255); if (glow) for (int k = 0; k < w*h; k++) { float *p = i[0].p + 4*k; p[3] = fmaxf(p[0], fmaxf(p[1], p[2])); }
        for (int l = 1; l < LV; l++) i[l] = half(&i[l-1]); }
    field f = fit(A, B, LV), g = fit(B, A, LV);
    /* how badly the two meet half-way, over all that is solid there: 0 to 1 */
    float bad = 0, all = 1; for (int y = 0; y < h; y += 2) for (int x = 0; x < w; x += 2) { float p[4], q[4], d = 0; bent(&A[0], &f, (float)x, (float)y, .5f, p); bent(&B[0], &g, (float)x, (float)y, .5f, q); if (p[3] + q[3] < 64) continue; for (int c = 0; c < 4; c++) d += fabsf(p[c] - q[c]); bad += fminf(d/400, 1); all++; }
    bad /= all;
    float *pq = malloc((size_t)(w*h)*32), *df = malloc((size_t)(w*h)*4);
    if (bad <= limit || fire) for (int k = 0; k < n; k++) { float t = (float)(k + 1)/(float)(n + 1), near = t > .5f;
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { float *p = pq + 8*(y*w + x), d = 0; bent(&A[0], &f, (float)x, (float)y, t, p); bent(&B[0], &g, (float)x, (float)y, 1 - t, p + 4); for (int c = 0; c < 4; c++) d += fabsf(p[c] - p[4 + c]); df[y*w + x] = fire ? 0 : fminf(fmaxf((d - 60)/100, 0), 1); }
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { float *p = pq + 8*(y*w + x), d = 0; for (int j = y > 1 ? y - 2 : 0; j <= y + 2 && j < h; j++) for (int i = x > 1 ? x - 2 : 0; i <= x + 2 && i < w; i++) d = fmaxf(d, df[j*w + i]);      /* where they do not agree: the nearer one, no mixture */
            float m = t + (near - t)*d; unsigned o = 0; for (int c = 0; c < 4; c++) o |= (unsigned)(p[c]*(1 - m) + p[4 + c]*m + .5f) << 8*c; out[k][y*w + x] = glow ? o & 0xffffff : o; } }
    free(pq); free(df);
    free(f.v); free(f.solid); free(g.v); free(g.solid); for (int l = 0; l < LV; l++) { free(A[l].p); free(B[l].p); }
    return fire ? 0 : bad;
}
