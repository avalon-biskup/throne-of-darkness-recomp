/* Puts files of a folder into a copy of a LOT archive (as tools/lot.py merge): how the English texts get into the game. */
#include "runtime.h"
#include <SDL3/SDL.h>
#include <dirent.h>
#include <sys/stat.h>
typedef struct { u8 *p; size_t n, cap; } buf;
static void add(buf *b, const void *p, size_t n) { if (b->n + n > b->cap) { b->cap = (b->n + n)*2; b->p = realloc(b->p, b->cap); } memcpy(b->p + b->n, p, n); b->n += n; }
static void add32(buf *b, u32 v) { add(b, &v, 4); }
typedef struct { const u8 *b; size_t n, p; FILE *in, *out; const char *folder; u32 used; int bad; } job;
static u32 r32(job *j) { u32 v = 0; if (j->p + 4 > j->n) j->bad = 1; else memcpy(&v, j->b + j->p, 4); j->p += 4; return v; }
static void name(job *j, char *s) { u32 n = j->p < j->n ? j->b[j->p] : 0; if (j->p + 1 + n > j->n) { j->bad = 1; n = 0; } memcpy(s, j->b + j->p + 1, n); s[n] = 0; j->p += 1 + n; if (strchr(s, '/') || strchr(s, '\\') || !strcmp(s, "..")) j->bad = 1; }
static int inside(const char *dir, const char *nm, char *out, size_t cap) {              /* capitals do not matter */
    DIR *d = *dir ? opendir(dir) : 0; struct dirent *e; int hit = 0; if (d) { while (!hit && (e = readdir(d))) if (!SDL_strcasecmp(e->d_name, nm)) hit = snprintf(out, cap, "%s/%s", dir, e->d_name) < (int)cap; closedir(d); } if (!hit) *out = 0; return hit; }
static int copy(FILE *in, FILE *out, u32 n) { static u8 b[1 << 16]; while (n) { size_t k = n < sizeof b ? n : sizeof b; if (fread(b, 1, k, in) != k || fwrite(b, 1, k, out) != k) return 0; n -= (u32)k; } return 1; }
static void dir(job *j, const char *disk, buf *o, int deep) {
    char s[256], p[1024]; u8 l; u32 n = r32(j); add32(o, n); if (deep > 40) j->bad = 1;
    for (u32 k = 0; k < n && !j->bad; k++) {
        name(j, s); u32 size = r32(j), at = r32(j), x = r32(j), y = r32(j); if (j->bad) return; FILE *f = inside(disk, s, p, sizeof p) ? fopen(p, "rb") : 0; u32 to = (u32)ftello(j->out);
        if (f) { fseeko(f, 0, SEEK_END); size = (u32)ftello(f); fseeko(f, 0, SEEK_SET); j->used++; } else fseeko(j->in, at, SEEK_SET);
        if (!copy(f ? f : j->in, j->out, size)) j->bad = 1; if (f) fclose(f);
        l = (u8)strlen(s); add(o, &l, 1); add(o, s, l); add32(o, size); add32(o, to); add32(o, x); add32(o, y); }
    n = r32(j); add32(o, n);
    for (u32 k = 0; k < n && !j->bad; k++) { name(j, s); l = (u8)strlen(s); add(o, &l, 1); add(o, s, l); inside(disk, s, p, sizeof p); dir(j, p, o, deep + 1); }
}
int lot_merge(const char *in, const char *folder, const char *out) {
    job j = {.in = fopen(in, "rb"), .folder = folder}; u32 n = 0; buf b = {0}, o = {0}, z = {0}; if (!j.in) { fprintf(stderr, "cannot read %s\n", in); return 1; }
    fseeko(j.in, -4, SEEK_END); off_t end = ftello(j.in); if (fread(&n, 4, 1, j.in) != 1 || (off_t)n > end || !n) goto no; u8 *d = malloc(n); fseeko(j.in, end - (off_t)n, SEEK_SET); if (fread(d, 1, n, j.in) != n) goto no;
    for (u32 p = 0; p < n && d[p]; ) { if (p + 5 > n || d[p] != 1 || memcmp(d + p + 1, d + p + 3, 2)) goto no; u32 c = (u32)(d[p+1] | d[p+2] << 8) + 1; if (p + 5 + c > n) goto no; add(&b, d + p + 5, c); p += 5 + c; }
    j.b = b.p; j.n = b.n; if (r32(&j) != 0xbeefface || !(j.out = fopen(out, "wb"))) goto no;
    add32(&o, 0xbeefface); dir(&j, folder, &o, 0); if (j.bad) { fclose(j.out); goto no; }
    for (size_t k = 0; k < o.n; k += 65536) { u16 c = (u16)((o.n - k < 65536 ? o.n - k : 65536) - 1); u8 one = 1; add(&z, &one, 1); add(&z, &c, 2); add(&z, &c, 2); add(&z, o.p + k, (size_t)c + 1); }
    u8 zero = 0; add(&z, &zero, 1); add32(&z, (u32)z.n); int ok = fwrite(z.p, 1, z.n, j.out) == z.n; if (fclose(j.out)) ok = 0; printf("%u files replaced\n", j.used); return !ok;
no: fprintf(stderr, "%s cannot be converted\n", in); return 1;
}
