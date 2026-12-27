/* Pictures of RGBA pixels in the QOI format (qoiformat.org): lossless, and hundreds of times faster to write than PNG. */
#pragma once
#include "runtime.h"
#define QOI_HASH(p) ((((p) & 255)*3 + ((p) >> 8 & 255)*5 + ((p) >> 16 & 255)*7 + ((p) >> 24)*11) & 63)
static inline size_t qoi_write(const u32 *px, u32 w, u32 h, u8 *o) {         /* o: w*h*5 + 22 bytes */
    u8 *s = o; u32 seen[64] = {0}, was = 0xff000000, run = 0; size_t n = (size_t)w*h; memcpy(o, "qoif", 4); u8 head[10] = {(u8)(w >> 24), (u8)(w >> 16), (u8)(w >> 8), (u8)w, (u8)(h >> 24), (u8)(h >> 16), (u8)(h >> 8), (u8)h, 4, 0}; memcpy(o + 4, head, 10); o += 14;
    for (size_t k = 0; k < n; k++) { u32 p = px[k]; if (p == was) { if (++run == 62 || k + 1 == n) { *o++ = (u8)(0xc0 | (run - 1)); run = 0; } continue; } if (run) { *o++ = (u8)(0xc0 | (run - 1)); run = 0; }
        u32 i = QOI_HASH(p); if (seen[i] == p) *o++ = (u8)i;
        else { seen[i] = p; if ((p ^ was) >> 24) { *o++ = 0xff; memcpy(o, &p, 4); o += 4; }
            else { int r = (s8)((p & 255) - (was & 255)), g = (s8)((p >> 8 & 255) - (was >> 8 & 255)), b = (s8)((p >> 16 & 255) - (was >> 16 & 255)), rg = (s8)(r - g), bg = (s8)(b - g);
                if (r >= -2 && r < 2 && g >= -2 && g < 2 && b >= -2 && b < 2) *o++ = (u8)(0x40 | (r + 2) << 4 | (g + 2) << 2 | (b + 2));
                else if (g >= -32 && g < 32 && rg >= -8 && rg < 8 && bg >= -8 && bg < 8) { *o++ = (u8)(0x80 | (g + 32)); *o++ = (u8)((rg + 8) << 4 | (bg + 8)); } else { *o++ = 0xfe; memcpy(o, &p, 3); o += 3; } } } was = p; }
    memset(o, 0, 7); o[7] = 1; return (size_t)(o + 8 - s);
}
static inline u32 *qoi_read(const u8 *b, size_t size, int *w_, int *h_) {
    if (size < 22 || memcmp(b, "qoif", 4)) return 0; u32 w = (u32)b[4] << 24 | (u32)b[5] << 16 | (u32)b[6] << 8 | b[7], h = (u32)b[8] << 24 | (u32)b[9] << 16 | (u32)b[10] << 8 | b[11]; if (!w || !h || w > 16384 || h > 16384) return 0;
    size_t n = (size_t)w*h, q = 14, e = size - 8; u32 *o = malloc(n*4), seen[64] = {0}, p = 0xff000000, run = 0; if (!o) return 0;
    for (size_t k = 0; k < n; k++) { if (run) run--; else if (q < e) { u32 c = b[q++];
            if (c == 0xfe) { memcpy(&p, b + q, 3); q += 3; } else if (c == 0xff) { memcpy(&p, b + q, 4); q += 4; } else if (c < 0x40) p = seen[c]; else if (c >= 0xc0) run = c & 63;
            else { int r, g, bl; if (c < 0x80) { r = (int)(c >> 4 & 3) - 2; g = (int)(c >> 2 & 3) - 2; bl = (int)(c & 3) - 2; } else { u32 d = b[q++]; g = (int)(c & 63) - 32; r = g + (int)(d >> 4) - 8; bl = g + (int)(d & 15) - 8; }
                p = (p & 0xff000000) | (((p & 255) + (u32)r) & 255) | (((p >> 8 & 255) + (u32)g) & 255) << 8 | (((p >> 16 & 255) + (u32)bl) & 255) << 16; }
            seen[QOI_HASH(p)] = p; } o[k] = p; }
    *w_ = (int)w; *h_ = (int)h; return o;
}
