/* DirectDraw 1: 16-bit surfaces in guest memory.  Flip hands the finished picture to video.c. */
#include "runtime.h"
typedef struct { int w, h, pitch, primary; u32 bits, obj, back; } surf;
int win_w = 800, win_h = 600;
static surf surfs[64]; static int nsurf, mode_w = 640, mode_h = 480;
void screen_size(int *w, int *h) { *w = mode_w; *h = mode_h; }
static const api dd_m[], sf_m[];
static surf *S(u32 o) { return &surfs[L32(g_mem, o + 4)]; }
static surf *new_surf(int w, int h) {
    int k = 0; while (k < nsurf && surfs[k].bits) k++; if (k == 64) { fprintf(stderr, "too many surfaces\n"); quit(1); } if (k == nsurf) nsurf++;
    surf *s = &surfs[k]; memset(s, 0, sizeof *s); s->w = w; s->h = h; s->pitch = w*2; s->bits = heap_alloc((u32)(s->pitch*(h + 1)), 1); s->obj = com_new("IDirectDrawSurface", sf_m, 36, (u32)k); return s;
}
static void desc(u8 *m, u32 d, surf *s, u32 bits) {
    memset(m + d, 0, 108); W32(m, d, 108); W32(m, d+4, 0x100f); W32(m, d+8, (u32)s->h); W32(m, d+12, (u32)s->w); W32(m, d+16, (u32)s->pitch); W32(m, d+36, bits);
    W32(m, d+72, 32); W32(m, d+76, 0x40); W32(m, d+84, 16); W32(m, d+88, 0xf800); W32(m, d+92, 0x7e0); W32(m, d+96, 0x1f); W32(m, d+104, s->primary ? 0x218 : 0x40);
}
static void shown(surf *s) { if (s->primary) video_frame(g_mem + s->bits, s->w, s->h, s->pitch); }
API(DirectDrawCreate) { U W32(m, a[1], com_new("IDirectDraw", dd_m, 23, 0)); return 0; }
API(SetDisplayMode) { U if (g_verbose) fprintf(stderr, "display mode %u x %u x %u\n", a[1], a[2], a[3]); mode_w = (int)a[1]; mode_h = (int)a[2]; return 0; }
API(CreateSurface) { U u32 d = a[1], fl = L32(m, d+4), caps = L32(m, d+104); surf *s = caps & 0x200 ? new_surf(mode_w, mode_h) : new_surf((int)L32(m, d+12), (int)L32(m, d+8));
    if (caps & 0x200) { s->primary = 1; if (fl & 0x20) s->back = new_surf(s->w, s->h)->obj; } W32(m, a[2], s->obj); return 0; }
API(EnumDisplayModes) { U u32 d = heap_alloc(108, 1); static const int md[][2] = {{640,480},{800,600},{1024,768}};
    for (int k = 0; k < 3; k++) { surf s = {.w = md[k][0], .h = md[k][1], .pitch = md[k][0]*2}; desc(m, d, &s, 0); u32 x[2] = {d, a[3]}; if (!guest_call(a[4], 2, x)) break; } heap_free(d); return 0; }
API(GetDisplayMode) { U surf s = {.w = mode_w, .h = mode_h, .pitch = mode_w*2}; desc(m, a[1], &s, 0); return 0; }
API(GetCaps) { U for (int k = 1; k < 3; k++) if (a[k]) { u32 n = L32(m, a[k]); memset(m + a[k] + 4, 0, n - 4); W32(m, a[k] + 4, 0x40); } return 0; }
API(GetVerticalBlankStatus) { U W32(m, a[1], 1); return 0; }
static const api dd_m[23] = { {"QueryInterface",3,api_qi},{"AddRef",1,api_one},{"Release",1,api_ok},{"Compact",1,api_ok},{"CreateClipper",4,api_ok},{"CreatePalette"},E(CreateSurface,4) {"DuplicateSurface"},
    E(EnumDisplayModes,5) {"EnumSurfaces"},{"FlipToGDISurface",1,api_ok},E(GetCaps,3) E(GetDisplayMode,2) {"GetFourCCCodes"},{"GetGDISurface"},{"GetMonitorFrequency"},{"GetScanLine"},E(GetVerticalBlankStatus,2)
    {"Initialize",2,api_ok},{"RestoreDisplayMode",1,api_ok},{"SetCooperativeLevel",3,api_ok},E(SetDisplayMode,4) {"WaitForVerticalBlank",3,api_ok} };
API(sf_Release) { U surf *s = S(a[0]); if (!s->primary) return 0; if (s->back) { surf *b = S(s->back); heap_free(b->bits); b->bits = 0; } heap_free(s->bits); s->bits = 0; return 0; }
API(GetAttachedSurface) { U W32(m, a[2], S(a[0])->back); return 0; }
API(Flip) { U surf *s = S(a[0]); if (s->back) { surf *b = S(s->back); u32 t = b->bits; b->bits = s->bits; s->bits = t; } shown(s); return 0; }
API(Lock) { U surf *s = S(a[0]); u32 o = 0; if (a[1]) o = L32(m, a[1])*2 + L32(m, a[1]+4)*(u32)s->pitch; desc(m, a[2], s, s->bits + o); return 0; }
API(Unlock) { U shown(S(a[0])); return 0; }
API(GetSurfaceDesc) { U desc(m, a[1], S(a[0]), 0); return 0; }
API(GetPixelFormat) { U u32 d = heap_alloc(108, 1); desc(m, d, S(a[0]), 0); memcpy(m + a[1], m + d + 72, 32); heap_free(d); return 0; }
static void rect(u8 *m, u32 p, surf *s, int *r) { for (u32 k = 0; k < 4; k++) r[k] = p ? (int)L32(m, p + 4*k) : k == 2 ? s->w : k == 3 ? s->h : 0; }
API(Blt) { U surf *d = S(a[0]), *s = a[2] ? S(a[2]) : 0; int r[4], q[4]; rect(m, a[1], d, r); if (r[0] < 0 || r[1] < 0 || r[2] > d->w || r[3] > d->h) return 0x80070057u;
    if (a[4] & 0x400) { u16 v = L16(m, a[5] + 80); for (int y = r[1]; y < r[3]; y++) for (int x = r[0]; x < r[2]; x++) W16(m, d->bits + (u32)(y*d->pitch + x*2), v); }
    else if (s) { rect(m, a[3], s, q); int w = r[2]-r[0], h = r[3]-r[1]; for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) W16(m, d->bits + (u32)((r[1]+y)*d->pitch + (r[0]+x)*2), L16(m, s->bits + (u32)((q[1]+y*(q[3]-q[1])/h)*s->pitch + (q[0]+x*(q[2]-q[0])/w)*2))); }
    shown(d); return 0; }
API(BltFast) { U surf *d = S(a[0]), *s = S(a[3]); int q[4]; rect(m, a[4], s, q); for (int y = q[1]; y < q[3]; y++) for (int x = q[0]; x < q[2]; x++) { int X = (int)a[1]+x-q[0], Y = (int)a[2]+y-q[1];
    if (X >= 0 && Y >= 0 && X < d->w && Y < d->h) W16(m, d->bits + (u32)(Y*d->pitch + X*2), L16(m, s->bits + (u32)(y*s->pitch + x*2))); } shown(d); return 0; }
API(GetDC) { U W32(m, a[1], 0x2000); return 0; }
static const api sf_m[36] = { {"QueryInterface",3,api_qi},{"AddRef",1,api_one},{"Release",1,api_sf_Release},{"AddAttachedSurface",2,api_ok},{"AddOverlayDirtyRect"},E(Blt,6) {"BltBatch"},E(BltFast,6) {"DeleteAttachedSurface",3,api_ok},
    {"EnumAttachedSurfaces"},{"EnumOverlayZOrders"},E(Flip,3) E(GetAttachedSurface,3) {"GetBltStatus",2,api_ok},{"GetCaps"},{"GetClipper"},{"GetColorKey"},E(GetDC,2) {"GetFlipStatus",2,api_ok},{"GetOverlayPosition"},{"GetPalette"},
    E(GetPixelFormat,2) E(GetSurfaceDesc,2) {"Initialize"},{"IsLost",1,api_ok},E(Lock,5) {"ReleaseDC",2,api_ok},{"Restore",1,api_ok},{"SetClipper",2,api_ok},{"SetColorKey",3,api_ok},{"SetOverlayPosition"},{"SetPalette"},E(Unlock,2) };
const api ddraw_apis[] = { E(DirectDrawCreate,3) {0} };
