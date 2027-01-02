/* KERNEL32, ADVAPI32, VERSION and the timers of WINMM.  Anything not listed stops the program with its name and arguments. */
#include "runtime.h"
#include <time.h>
#include <ctype.h>
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include <SDL3/SDL.h>
#ifdef _WIN32
#define mkdir(p, mode) mkdir(p)
#endif
#define err (c->err)
int g_verbose;
static double speed = 1; static u64 base_real, base_game;       /* the clock can run faster in tests */
u64 now_us(void) { u64 r = SDL_GetTicksNS()/1000; return speed == 1 && !base_real ? r + 1000000 : base_game + (u64)((double)(r - base_real)*speed); }
void clock_speed(double v) { u64 g = now_us(); base_real = SDL_GetTicksNS()/1000; base_game = g; speed = v; }

/* ---- heap: four size classes per power of two, 16-byte header (size, class, next free) */
static u32 h_next = HEAP_LO, h_mapped = HEAP_LO, h_free[128];
static u32 class_size(u32 k) { return (4 + (k & 3)) << (k >> 2); }
static u32 class_of(u32 n) { u32 e = 31 - (u32)__builtin_clz(n); u32 k = (e - 2)*4 + ((n >> (e - 2)) & 3); return class_size(k) < n ? k + 1 : k; }
u32 heap_alloc(u32 size, int zero) {
    if (size > 0x20000000u) return 0;
    u32 k = class_of((size + 16 + 15) & ~15u); while (class_size(k) & 15) k++;
    u32 n = class_size(k), p = h_free[k];
    if (p) h_free[k] = L32(g_mem, p + 8);
    else {
        if ((u64)h_next + n > HEAP_HI) { fprintf(stderr, "guest heap full (%u asked)\n", size); return 0; }
        p = h_next; h_next += n;
        if (h_next > h_mapped) { u32 z = (h_next - h_mapped + 0xfffff) & ~0xfffffu; mem_map(h_mapped, z); h_mapped += z; }
    }
    W32(g_mem, p, size); W32(g_mem, p + 4, k | 0xa5000000u);
    if (zero) memset(g_mem + p + 16, 0, size);
    return p + 16;
}
void heap_free(u32 p) {
    if (!p) return;
    u32 b = p - 16, k = L32(g_mem, b + 4);
    if (b < HEAP_LO || b >= h_next || k >> 24 != 0xa5) { fprintf(stderr, "bad free %x\n", p); return; }
    k &= 0xff; W32(g_mem, b + 4, k); W32(g_mem, b + 8, h_free[k]); h_free[k] = b;
}
u32 heap_size(u32 p) { return L32(g_mem, p - 16); }
static u32 v_next = VIRT_LO;

/* ---- kernel objects */
enum { NONE, FILE_, EVENT, SEMAPHORE, MUTEX, THREAD, FIND, KEY, PROCESS };
typedef struct thread { int done; u32 code; int suspended; } thread;
typedef struct { int kind; FILE *f; int op; int manual, count, max; CPU *owner; thread *t; char **names; int n, at; char path[300]; } object;
static object objs[4096];
static u32 obj_new(int kind) { for (u32 k = 64; k < 4096; k++) if (!objs[k].kind) { memset(&objs[k], 0, sizeof *objs); objs[k].kind = kind; return k*4; } fprintf(stderr, "out of handles\n"); return 0; }
static object *obj(u32 h, int kind) { return h/4 < 4096 && !(h & 3) && objs[h/4].kind && (!kind || objs[h/4].kind == kind) ? &objs[h/4] : 0; }
static int try_take(object *o) {
    switch (o->kind) {
        case EVENT: if (!o->count) return 0; if (!o->manual) o->count = 0; return 1;
        case SEMAPHORE: if (!o->count) return 0; o->count--; return 1;
        case MUTEX: if (o->count && o->owner != t_cpu) return 0; o->count++; o->owner = t_cpu; return 1;
        case THREAD: return o->t->done;
    }
    return 1;
}
static int ready(object *o) { return o->kind == EVENT || o->kind == SEMAPHORE ? o->count : o->kind == MUTEX ? !o->count || o->owner == t_cpu : o->kind == THREAD ? o->t->done : 1; }
int msgs_waiting(void);
/* Wait for one or all of n objects, or for window messages (msgs): index, n for messages, 0x102 when time runs out. */
u32 wait_for(u32 n, const u32 *h, int all, u32 ms, int msgs) {
    u64 until = ms == 0xffffffffu ? ~0ull : now_us() + (u64)ms*1000;
    for (;;) {
        if (all) { u32 k = 0; while (k < n) { object *o = obj(h[k], 0); if (o && !ready(o)) break; k++; }
            if (k == n) { for (k = 0; k < n; k++) { object *o = obj(h[k], 0); if (o) try_take(o); } return 0; } }
        else for (u32 k = 0; k < n; k++) { object *o = obj(h[k], 0); if (!o) { fprintf(stderr, "wait on bad handle %x\n", h[k]); return 0xffffffffu; } if (try_take(o)) return k; }
        if (msgs && msgs_waiting()) return n;
        if (now_us() >= until) return 0x102;
        lock_wait(until);
    }
}
API(WaitForSingleObject) { U return wait_for(1, a, 0, a[1], 0); }
API(WaitForSingleObjectEx) { U return wait_for(1, a, 0, a[1], 0); }
API(WaitForMultipleObjects) { U u32 h[64], n = a[0] > 64 ? 64 : a[0]; for (u32 k = 0; k < n; k++) h[k] = L32(m, a[1] + 4*k); return wait_for(n, h, a[2] != 0, a[3], 0); }
API(MsgWaitForMultipleObjects) { U u32 h[64], n = a[0] > 63 ? 63 : a[0]; for (u32 k = 0; k < n; k++) h[k] = L32(m, a[1] + 4*k); return wait_for(n, h, a[2] != 0, a[3], 1); }
API(CreateEventA) { U u32 h = obj_new(EVENT); objs[h/4].manual = a[1] != 0; objs[h/4].count = a[2] != 0; err = 0; return h; }
API(SetEvent) { U object *o = obj(a[0], EVENT); if (o) { o->count = 1; lock_signal(); } return o != 0; }
API(ResetEvent) { U object *o = obj(a[0], EVENT); if (o) o->count = 0; return o != 0; }
void event_set(u32 h) { object *o = obj(h, EVENT); if (o) { o->count = 1; lock_signal(); } }
API(CreateSemaphoreA) { U u32 h = obj_new(SEMAPHORE); objs[h/4].count = (int)a[1]; objs[h/4].max = (int)a[2]; err = 0; return h; }
API(ReleaseSemaphore) { U object *o = obj(a[0], SEMAPHORE); if (!o || o->count + (int)a[1] > o->max) return 0; if (a[2]) W32(m, a[2], (u32)o->count); o->count += (int)a[1]; lock_signal(); return 1; }
API(CreateMutexA) { U u32 h = obj_new(MUTEX); if (a[1]) { objs[h/4].count = 1; objs[h/4].owner = c; } err = 0; return h; }
API(ReleaseMutex) { U object *o = obj(a[0], MUTEX); if (!o || !o->count || o->owner != c) return 0; if (!--o->count) lock_signal(); return 1; }
/* critical section: +4 lock count, +8 recursion, +12 owner */
API(InitializeCriticalSection) { U memset(m + a[0], 0, 24); W32(m, a[0] + 4, 0xffffffffu); return 0; }
API(EnterCriticalSection) { U u32 p = a[0]; while (L32(m, p + 12) && L32(m, p + 12) != c->id) lock_wait(~0ull); W32(m, p + 12, c->id); W32(m, p + 8, L32(m, p + 8) + 1); return 0; }
API(LeaveCriticalSection) { U u32 p = a[0], n = L32(m, p + 8) - 1; W32(m, p + 8, n); if (!n) { W32(m, p + 12, 0); lock_signal(); } return 0; }
API(CreateThread) { U u32 h = obj_new(THREAD); CPU *t = thread_cpu(a[1]); t->th = objs[h/4].t = calloc(1, sizeof(thread)); t->th->suspended = (a[4] & 4) != 0;
    if (a[5]) W32(m, a[5], t->id); if (g_verbose) fprintf(stderr, "thread %u at %x from %x\n", t->id, a[2], L32(m, c->esp)); thread_start(t, a[2], a[3]); return h; }
int thread_ready(CPU *c) { return !c->th->suspended; }
void thread_ended(CPU *c, u32 code) { if (c->th) { c->th->done = 1; c->th->code = code; } lock_signal(); }
API(ResumeThread) { U object *o = obj(a[0], THREAD); if (!o) return 0xffffffffu; u32 r = (u32)o->t->suspended; o->t->suspended = 0; lock_signal(); return r; }
API(ExitThread) { U thread_ended(c, a[0]); lock_leave(); for (;;) SDL_Delay(1000000); }       /* the host thread stays asleep */
API(GetExitCodeProcess) { U W32(m, a[1], 0); return 1; }
API(GetCurrentThreadId) { U return c->id; }
API(GetCurrentThread) { U return 0xfffffffeu; }
API(GetCurrentProcess) { U return 0xffffffffu; }
API(GetThreadTimes) { U u64 t = now_us()*10; W64(m, a[1], 0); W64(m, a[2], 0); W64(m, a[3], 0); W64(m, a[4], t); return 1; }
API(Sleep) { U if (!a[0]) { lock_leave(); lock_enter(); return 0; } u64 u = a[0] == 0xffffffffu ? ~0ull : now_us() + (u64)a[0]*1000; while (now_us() < u) lock_wait(u); return 0; }
static u32 tls_used, tls[64][64];
API(TlsAlloc) { U for (u32 k = 0; k < 32; k++) if (!(tls_used >> k & 1)) { tls_used |= 1u << k; return k; } return 0xffffffffu; }
API(TlsFree) { U tls_used &= ~(1u << (a[0] & 31)); return 1; }
API(TlsGetValue) { U err = 0; return tls[c->id & 63][a[0] & 31]; }
API(TlsSetValue) { U tls[c->id & 63][a[0] & 31] = a[1]; return 1; }
API(InterlockedIncrement) { U u32 v = L32(m, a[0]) + 1; W32(m, a[0], v); return v; }
API(InterlockedDecrement) { U u32 v = L32(m, a[0]) - 1; W32(m, a[0], v); return v; }
API(InterlockedExchange) { U u32 v = L32(m, a[0]); W32(m, a[0], a[1]); return v; }

/* ---- files: Windows paths, without case.  The game folder is only read; what the game writes goes to the user folder. */
char g_game[1024], g_user[1024];
static const char *rel_path(const char *w) {
    if (w[0] && w[1] == ':') w += 2;
    for (;;) { if (*w == '\\' || *w == '/') w++; else if (*w == '.' && (w[1] == '\\' || w[1] == '/')) w += 2; else break; }
    if (!strncasecmp(w, "throne\\", 7)) w += 7; else if (!strcasecmp(w, "throne")) w += 6;
    return w;
}
static int find_path(const char *root, const char *w, char *out, int mk) {
    strcpy(out, root);
    while (*w) {
        char part[256]; int n = 0; struct stat st;
        while (*w && *w != '\\' && *w != '/') { if (n < 255) part[n++] = *w; w++; }
        part[n] = 0; while (*w == '\\' || *w == '/') w++;
        if (!n || !strcmp(part, ".")) continue;
        size_t L = strlen(out); if (L + strlen(part) > 1000) return 0;
        snprintf(out + L, 1400 - L, "/%s", part); if (!stat(out, &st)) continue;
        out[L] = 0; DIR *d = opendir(out); struct dirent *e; char hit[256] = ""; if (!d) return 0;
        while ((e = readdir(d))) if (!strcasecmp(e->d_name, part)) { snprintf(hit, sizeof hit, "%s", e->d_name); break; }
        closedir(d);
        if (!hit[0]) { if (!mk) return 0; strcpy(hit, part); if (*w || mk == 2) { char t[1300]; snprintf(t, sizeof t, "%s/%s", out, hit); mkdir(t, 0755); } }
        snprintf(out + L, 1400 - L, "/%s", hit);
    }
    return 1;
}
static int is_file(const char *p, int dir) { struct stat s; return !stat(p, &s) && S_ISDIR(s.st_mode) == dir; }
int find_guest(const char *w, char *out) { const char *r = rel_path(w); return (find_path(g_user, r, out, 0) && is_file(out, 0)) || (find_path(g_game, r, out, 0) && is_file(out, 0)); }
FILE *open_guest(const char *w, int write) {
    char p[1400], q[1400]; const char *r = rel_path(w); if (!*r) return 0;
    if (!write) return find_guest(w, p) ? fopen(p, "rb") : 0;
    if (find_path(g_user, r, p, 0) && is_file(p, 0)) return fopen(p, "r+b");
    if (!find_path(g_game, r, q, 0) || !is_file(q, 0) || !find_path(g_user, r, p, 1)) return 0;    /* changing a file of the game: change a copy */
    FILE *i = fopen(q, "rb"), *o = fopen(p, "w+b"); char b[65536]; size_t n; if (i && o) while ((n = fread(b, 1, sizeof b, i))) fwrite(b, 1, n, o);
    if (i) fclose(i); if (o) rewind(o); return o;
}
/* A saved game (Saved\\Games\\*.gex) that has been written: sps.c says so on the screen; the game itself says nothing. */
_Atomic int g_saved;                    /* 1: written, 2: that failed */
static int is_save(const char *w) { size_t n = strlen(w); return n > 4 && !strcasecmp(w + n - 4, ".gex"); }
API(CreateFileA) { U
    const char *w = STR(a[0]); int write = (a[1] & 0x50000000u) != 0; u32 how = a[4]; char p[1400]; FILE *f = 0; int there = find_guest(w, p);
    if (how == 1 && there) { err = 80; return 0xffffffffu; }
    if ((how == 3 || how == 4) && there) f = open_guest(w, write);
    else if (how != 3 && write && find_path(g_user, rel_path(w), p, 1) && !is_file(p, 1)) f = fopen(p, "w+b");
    if (g_verbose) fprintf(stderr, "open %s %s-> %s\n", w, write ? "for writing " : "", f ? "ok" : "not found");
    if (!f) { if (write && is_save(w)) g_saved = 2; err = 2; return 0xffffffffu; }
    u32 h = obj_new(FILE_); objs[h/4].f = f; snprintf(objs[h/4].path, sizeof objs->path, "%s", w); err = how == 4 && there ? 183 : 0; return h;
}
FILE *handle_file(u32 h) { object *o = obj(h, FILE_); return o ? o->f : 0; }
/* C files need a seek between reading and writing */
static FILE *fop(u32 h, int op) { object *o = obj(h, FILE_); if (!o) return 0; if (o->op != op) { if (o->op) fseek(o->f, 0, SEEK_CUR); o->op = op; } return o->f; }
API(ReadFile) { U FILE *f = fop(a[0], 1); if (!f) { err = 6; if (a[3]) W32(m, a[3], 0); return 0; }
    u32 n = (u32)fread(m + a[1], 1, a[2], f); if (a[3]) W32(m, a[3], n); return 1; }
API(WriteFile) { U u32 n;
    if (a[0] == 0x104 || a[0] == 0x108) n = (u32)fwrite(m + a[1], 1, a[2], stderr);
    else { FILE *f = fop(a[0], 2); if (!f) { err = 6; return 0; } n = (u32)fwrite(m + a[1], 1, a[2], f); }
    if (a[3]) W32(m, a[3], n); return 1; }
API(SetFilePointer) { U FILE *f = handle_file(a[0]); if (!f) { err = 6; return 0xffffffffu; }
    if (fseek(f, (s32)a[1], (int)a[3])) { err = 131; return 0xffffffffu; } err = 0; return (u32)ftell(f); }
API(FlushFileBuffers) { U FILE *f = handle_file(a[0]); if (f) fflush(f); return 1; }
API(SetEndOfFile) { U FILE *f = handle_file(a[0]); if (f) { fflush(f); (void)!ftruncate(fileno(f), ftell(f)); } return 1; }
API(GetFileSize) { U FILE *f = handle_file(a[0]); if (!f) { err = 6; return 0xffffffffu; } struct stat s; fflush(f); fstat(fileno(f), &s); if (a[1]) W32(m, a[1], 0); err = 0; return (u32)s.st_size; }
#define FT(t) (((u64)(t) + 11644473600ull)*10000000ull)
API(GetFileTime) { U FILE *f = handle_file(a[0]); struct stat s; if (!f) return 0; fstat(fileno(f), &s); for (int k = 1; k < 4; k++) if (a[k]) W64(m, a[k], FT(s.st_mtime)); return 1; }
API(CloseHandle) { U object *o = obj(a[0], 0); if (!o) return a[0] >= 0xfffffff0u; if (o->f) { int save = o->kind == FILE_ && o->op == 2 && is_save(o->path), bad = save && (ferror(o->f) || getenv("RC_SAVEFAIL"));  /* RC_SAVEFAIL: tests */ if (o->kind == FILE_ && o->op == 1 && is_save(o->path) && ftell(o->f) > 65536) { void quests_loaded(void); quests_loaded(); } if (fclose(o->f)) bad = 1; if (save) g_saved = bad ? 2 : 1; } for (int k = 0; k < o->n; k++) free(o->names[k]); free(o->names); o->names = 0; o->f = 0; o->kind = NONE; return 1; }
API(GetFileAttributesA) { U char p[1400]; const char *r = rel_path(STR(a[0]));
    if (find_guest(STR(a[0]), p)) return 0x20; if ((find_path(g_user, r, p, 0) && is_file(p, 1)) || (find_path(g_game, r, p, 0) && is_file(p, 1))) return 0x10;
    err = 2; return 0xffffffffu; }
API(CreateDirectoryA) { U char p[1400]; if (find_path(g_user, rel_path(STR(a[0])), p, 0)) { err = 183; return 0; } return (u32)find_path(g_user, rel_path(STR(a[0])), p, 2); }
API(DeleteFileA) { U char p[1400]; if (g_verbose) fprintf(stderr, "delete %s\n", STR(a[0])); if (find_path(g_user, rel_path(STR(a[0])), p, 0) && !remove(p)) return 1; err = 2; return 0; }
static int wild(const char *p, const char *s) {
    if (!strcmp(p, "*.*")) p = "*";
    for (; *p; p++, s++) { if (*p == '*') { for (;; s++) { if (wild(p + 1, s)) return 1; if (!*s) return 0; } } if (!*s || (*p != '?' && tolower((u8)*p) != tolower((u8)*s))) return 0; }
    return !*s;
}
static int next_found(u8 *m, object *o, u32 p) {
    if (o->at >= o->n) return 0;
    const char *n = o->names[o->at++]; char w[600], q[1400]; snprintf(w, sizeof w, "%s\\%s", o->path, n); struct stat s = {0};
    if ((find_path(g_user, rel_path(w), q, 0) || find_path(g_game, rel_path(w), q, 0))) stat(q, &s);
    memset(m + p, 0, 318); W32(m, p, S_ISDIR(s.st_mode) ? 0x10 : 0x20); for (u32 k = 4; k < 28; k += 8) W64(m, p + k, FT(s.st_mtime)); W32(m, p + 32, (u32)s.st_size); snprintf(STR(p + 44), 260, "%s", n); return 1;
}
API(FindFirstFileA) { U char dir[300]; snprintf(dir, sizeof dir, "%s", STR(a[0])); char *q = strrchr(dir, '\\'), *q2 = strrchr(dir, '/'); if (q2 > q) q = q2; const char *pat = q ? q + 1 : dir; char only[300]; snprintf(only, sizeof only, "%s", pat); if (q) *q = 0; else dir[0] = 0;
    u32 h = obj_new(FIND); object *o = &objs[h/4]; snprintf(o->path, sizeof o->path, "%s", dir); const char *roots[2] = {g_user, g_game}; char p[1400];
    for (int r = 0; r < 2; r++) { if (!find_path(roots[r], rel_path(dir), p, 0)) continue; DIR *d = opendir(p); struct dirent *e; if (!d) continue;
        while ((e = readdir(d))) { if (e->d_name[0] == '.' || !wild(only, e->d_name)) continue; int k = 0; while (k < o->n && strcasecmp(o->names[k], e->d_name)) k++; if (k < o->n) continue;
            o->names = realloc(o->names, sizeof(char *)*(size_t)(o->n + 1)); o->names[o->n++] = strdup(e->d_name); } closedir(d); }
    if (g_verbose) fprintf(stderr, "find %s: %d\n", STR(a[0]), o->n);
    if (!next_found(m, o, a[1])) { o->kind = NONE; err = 2; return 0xffffffffu; } return h; }
API(FindNextFileA) { U object *o = obj(a[0], FIND); if (o && next_found(m, o, a[1])) return 1; err = 18; return 0; }
API(GetCurrentDirectoryA) { U strcpy(STR(a[1]), "C:\\THRONE"); return 9; }
API(GetFullPathNameA) { U const char *w = STR(a[0]); char t[600]; if (w[0] && w[1] == ':') snprintf(t, sizeof t, "%s", w); else snprintf(t, sizeof t, "C:\\THRONE\\%s", rel_path(w));
    if (strlen(t) + 1 > a[1]) return (u32)strlen(t) + 1; strcpy(STR(a[2]), t); if (a[3]) { char *q = strrchr(STR(a[2]), '\\'); W32(m, a[3], q ? (u32)((u8 *)q + 1 - m) : a[2]); } return (u32)strlen(t); }
API(GetDriveTypeA) { U return 3; }
API(GetLogicalDriveStringsA) { U if (a[0] >= 5) memcpy(m + a[1], "C:\\\0", 5); return 4; }
API(GetVolumeInformationA) { U if (a[1]) snprintf(STR(a[1]), a[2], "THRONE"); if (a[3]) W32(m, a[3], 0x12345678); if (a[4]) W32(m, a[4], 255); if (a[5]) W32(m, a[5], 6); if (a[6]) snprintf(STR(a[6]), a[7], "NTFS"); return 1; }
API(GetDiskFreeSpaceA) { U W32(m, a[1], 8); W32(m, a[2], 512); W32(m, a[3], 500000); W32(m, a[4], 1000000); return 1; }
/* ---- process */
API(GetVersion) { U return 0x08930005u; }       /* Windows 2000 */
API(GetVersionExA) { U W32(m, a[0]+4, 5); W32(m, a[0]+8, 0); W32(m, a[0]+12, 2195); W32(m, a[0]+16, 2); strcpy(STR(a[0]+20), "Service Pack 4"); return 1; }
API(GetCommandLineA) { U static u32 p; if (!p) { p = heap_alloc(600, 1); const char *x = getenv("TOD_ARGS"); snprintf(STR(p), 600, "C:\\THRONE\\Throne.exe %s", x ? x : ""); } return p; }
static u32 wide(u8 *m, const char *s) { u32 p = heap_alloc(2*(u32)strlen(s) + 2, 1); for (u32 k = 0; s[k]; k++) W16(m, p + 2*k, (u8)s[k]); return p; }
static char *narrow(u8 *m, u32 p, char *o, u32 n) { u32 k = 0; if (p) for (; k + 1 < n && L16(m, p + 2*k); k++) { u16 v = L16(m, p + 2*k); o[k] = v < 256 ? (char)v : '?'; } o[k] = 0; return o; }
API(GetCommandLineW) { static u32 p; if (!p) p = wide(m, STR(api_GetCommandLineA(c, m, a))); return p; }
API(GetStartupInfoA) { U memset(m + a[0], 0, 68); W32(m, a[0], 68); return 0; }
API(GetModuleHandleA) { U if (!a[0]) return rc_modules[0].base; for (u32 k = 0; k < rc_module_count; k++) if (!strncasecmp(STR(a[0]), rc_modules[k].file, strcspn(rc_modules[k].file, "."))) return rc_modules[k].base;
    return !strncasecmp(STR(a[0]), "kernel32", 8) || !strncasecmp(STR(a[0]), "user32", 6) ? 0x7fff0000u : 0; }
API(GetModuleHandleW) { U if (!a[0]) return rc_modules[0].base; char t[100]; narrow(m, a[0], t, sizeof t); return !strncasecmp(t, "kernel32", 8) || !strncasecmp(t, "user32", 6) ? 0x7fff0000u : 0; }
API(GetWindowsDirectoryA) { U if (a[1] < 11) return 11; strcpy(STR(a[0]), "C:\\WINDOWS"); return 10; }
API(GetModuleFileNameA) { U u32 k = 0; while (k < rc_module_count && rc_modules[k].base != a[0]) k++; snprintf(STR(a[1]), a[2], "C:\\THRONE\\%s", rc_modules[k < rc_module_count ? k : 0].file); return (u32)strlen(STR(a[1])); }
API(GetStdHandle) { U return a[0] == -10u ? 0x100 : a[0] == -11u ? 0x104 : 0x108; }
API(GetFileType) { U return (a[0] >> 4) == 0x10 ? 2 : 1; }
API(GetLastError) { U return err; }
API(SetLastError) { U err = a[0]; return 0; }
API(ExitProcess) { U fprintf(stderr, "game exited with code %d\n", (s32)a[0]); if (g_verbose > 2) report(c); quit(0); }
API(GetEnvironmentStrings) { U static u32 p; if (!p) p = heap_alloc(16, 1); return p; }
u32 api_ok(CPU *c, u8 *m, const u32 *a) { U return 0; }
u32 api_one(CPU *c, u8 *m, const u32 *a) { U return 1; }
u32 api_qi(CPU *c, u8 *m, const u32 *a) { U W32(m, a[2], a[0]); return 0; }
API(same) { U return a[0]; }
API(err2) { U return 2; }
API(GetACP) { U return 1252; }
API(GetCPInfo) { U memset(m + a[1], 0, 20); W32(m, a[1], 1); m[a[1] + 4] = '?'; return 1; }
API(MultiByteToWideChar) { U u32 n = a[3] == 0xffffffffu ? (u32)strlen(STR(a[2])) + 1 : a[3];
    if (!a[5]) return n; if (n > a[5]) n = a[5]; for (u32 k = 0; k < n; k++) W16(m, a[4] + 2*k, m[a[2] + k]); return n; }
API(WideCharToMultiByte) { U u32 n = a[3]; if (n == 0xffffffffu) { n = 0; while (L16(m, a[2] + 2*n)) n++; n++; }
    if (!a[5]) return n; if (n > a[5]) n = a[5]; for (u32 k = 0; k < n; k++) m[a[4] + k] = (u8)L16(m, a[2] + 2*k); return n; }
static u16 ctype1(u32 ch) { u16 r = 0; if (ch > 127) return ch >= 0xc0 && ch < 256 ? (ch < 0xdf ? 0x101 : 0x102) : 0;
    if (ch >= 'A' && ch <= 'Z') r |= 0x101; if (ch >= 'a' && ch <= 'z') r |= 0x102; if (ch >= '0' && ch <= '9') r |= 4;
    if (ch == ' ' || (ch >= 9 && ch <= 13)) r |= 8; if (ch > 32 && ch < 127 && !r) r |= 0x10; if (ch < 32 || ch == 127) r |= 0x20;
    if (ch == ' ' || ch == 9) r |= 0x40; if ((ch >= '0' && ch <= '9') || ((ch|32) >= 'a' && (ch|32) <= 'f')) r |= 0x80; return r; }
API(GetStringTypeW) { U if (a[0] != 1) return 0; for (u32 k = 0; k < a[2]; k++) W16(m, a[3] + 2*k, ctype1(L16(m, a[1] + 2*k))); return 1; }
API(GetStringTypeA) { U if (a[1] != 1) return 0; for (u32 k = 0; k < a[3]; k++) W16(m, a[4] + 2*k, ctype1(m[a[2] + k])); return 1; }
static u32 remap(u32 ch, u32 fl) { if ((fl & 0x100) && ((ch >= 'A' && ch <= 'Z') || (ch >= 0xc0 && ch <= 0xde && ch != 0xd7))) return ch + 32;
    if ((fl & 0x200) && ((ch >= 'a' && ch <= 'z') || (ch >= 0xe0 && ch <= 0xfe && ch != 0xf7))) return ch - 32; return ch; }
API(LCMapStringW) { U if (!a[5]) return a[3]; for (u32 k = 0; k < a[3] && k < a[5]; k++) W16(m, a[4] + 2*k, (u16)remap(L16(m, a[2] + 2*k), a[1])); return a[3]; }
API(LCMapStringA) { U if (!a[5]) return a[3]; for (u32 k = 0; k < a[3] && k < a[5]; k++) m[a[4] + k] = (u8)remap(m[a[2] + k], a[1]); return a[3]; }
API(CompareStringA) { U size_t n = a[3] == 0xffffffffu ? strlen(STR(a[2])) : a[3], k = a[5] == 0xffffffffu ? strlen(STR(a[4])) : a[5], z = n < k ? n : k;
    int r = a[1] & 1 ? strncasecmp(STR(a[2]), STR(a[4]), z) : strncmp(STR(a[2]), STR(a[4]), z); if (!r) r = n < k ? -1 : n > k; return r < 0 ? 1 : r ? 3 : 2; }
/* ---- memory */
API(HeapCreate) { U return 0x200; }
API(HeapAlloc) { U return heap_alloc(a[2], (a[1] & 8) != 0); }
API(HeapFree) { U heap_free(a[2]); return 1; }
API(HeapSize) { U return heap_size(a[2]); }
API(HeapReAlloc) { U u32 old = heap_size(a[2]), k = L32(m, a[2] - 12) & 0xff;
    if (a[3] + 16 <= class_size(k)) { W32(m, a[2] - 16, a[3]); if ((a[1] & 8) && a[3] > old) memset(m + a[2] + old, 0, a[3] - old); return a[2]; }
    if (a[1] & 0x10) return 0;
    u32 p = heap_alloc(a[3], (a[1] & 8) != 0); if (p) { memcpy(m + p, m + a[2], old < a[3] ? old : a[3]); heap_free(a[2]); } return p; }
API(VirtualAlloc) { U u32 p = a[0], n = (a[1] + 0xffff) & ~0xffffu; if (!p) { p = v_next; v_next += n; if (v_next > THREADS) { fprintf(stderr, "guest address space full\n"); return 0; } } mem_map(p, a[1]); return p; }
API(GlobalMemoryStatus) { U u32 p = a[0]; W32(m, p, 32); W32(m, p+4, 20); W32(m, p+8, 512u<<20); W32(m, p+12, 400u<<20); W32(m, p+16, 1024u<<20); W32(m, p+20, 900u<<20); W32(m, p+24, 0x7ffe0000u); W32(m, p+28, 0x70000000u); return 0; }
/* ---- time */
API(GetTickCount) { U return (u32)now_ms(); }
API(QueryPerformanceCounter) { U W64(m, a[0], now_us()); return 1; }
API(QueryPerformanceFrequency) { U W64(m, a[0], 1000000); return 1; }
static u32 put_time(u8 *m, u32 p, struct tm *t) { u16 v[8] = {(u16)(t->tm_year+1900),(u16)(t->tm_mon+1),(u16)t->tm_wday,(u16)t->tm_mday,(u16)t->tm_hour,(u16)t->tm_min,(u16)t->tm_sec,0}; memcpy(m + p, v, 16); return 1; }
API(GetLocalTime) { U time_t t = time(0); return put_time(m, a[0], localtime(&t)); }
API(GetSystemTime) { U time_t t = time(0); return put_time(m, a[0], gmtime(&t)); }
API(GetSystemTimeAsFileTime) { U W64(m, a[0], FT(time(0))); return 0; }
API(FileTimeToLocalFileTime) { U W64(m, a[1], L64(m, a[0])); return 1; }
API(FileTimeToSystemTime) { U time_t t = (time_t)(L64(m, a[0])/10000000ull - 11644473600ull); return put_time(m, a[1], gmtime(&t)); }
API(SystemTimeToFileTime) { U struct tm t = {0}; t.tm_year = L16(m, a[0]) - 1900; t.tm_mon = L16(m, a[0]+2) - 1; t.tm_mday = L16(m, a[0]+6); t.tm_hour = L16(m, a[0]+8); t.tm_min = L16(m, a[0]+10); t.tm_sec = L16(m, a[0]+12); t.tm_isdst = -1; W64(m, a[1], FT(mktime(&t))); return 1; }
API(GetTimeZoneInformation) { U memset(m + a[0], 0, 172); return 0; }
API(timeGetDevCaps) { U W32(m, a[0], 1); W32(m, a[0]+4, 1000000); return 0; }
/* timeSetEvent: each timer is a host thread with a guest CPU for its callback */
typedef struct { u32 id, ms, fn, user, flags; volatile int on; } timer; static timer timers[32];
static int SDLCALL run_timer(void *p) { timer *t = p; host_attach(); u64 next = now_us();
    while (t->on) { next += (u64)t->ms*1000; u64 n = now_us(); if (next > n) SDL_DelayNS((next - n)*1000); else next = n; if (!t->on) break;
        lock_enter(); if (t->on) { if (t->flags & 0x10) event_set(t->fn); else { u32 a[5] = {t->id, 0, t->user, 0, 0}; guest_call(t->fn, 5, a); } } lock_leave(); if (!(t->flags & 1)) break; }
    t->id = 0; return 0; }
API(timeSetEvent) { U for (u32 k = 0; k < 32; k++) if (!timers[k].id) { timers[k] = (timer){k + 1, a[0] ? a[0] : 1, a[2], a[3], a[4], 1}; if (g_verbose) fprintf(stderr, "timer every %u ms -> %x\n", a[0], a[2]);
    SDL_DetachThread(SDL_CreateThread(run_timer, "timer", &timers[k])); return k + 1; } return 0; }
API(timeKillEvent) { U if (a[0] - 1 < 32) timers[a[0] - 1].on = 0; return 0; }
/* ---- registry: kept in a text file of the user folder, one "key|name|type|hex" per line */
static char *reg_find(const char *key, const char *name, char *line, size_t n) { char p[1100], want[600]; snprintf(p, sizeof p, "%s/registry.txt", g_user); snprintf(want, sizeof want, "%s|%s|", key, name);
    FILE *f = fopen(p, "r"); char *r = 0; if (!f) return 0; while (fgets(line, (int)n, f)) if (!strncasecmp(line, want, strlen(want))) { r = line + strlen(want); break; } fclose(f); return r; }
static const char *reg_key(u32 h) { object *o = obj(h, KEY); return o ? o->path : h == 0x80000001u ? "HKCU" : h == 0x80000002u ? "HKLM" : "HKEY"; }
API(RegOpenKeyExA) { U if (g_verbose) fprintf(stderr, "registry key %s\\%s\n", reg_key(a[0]), a[1] ? STR(a[1]) : ""); u32 h = obj_new(KEY); snprintf(objs[h/4].path, 300, "%s\\%s", reg_key(a[0]), a[1] ? STR(a[1]) : ""); W32(m, a[4], h); return 0; }
API(RegCreateKeyExA) { U u32 h = obj_new(KEY); snprintf(objs[h/4].path, 300, "%s\\%s", reg_key(a[0]), STR(a[1])); W32(m, a[7], h); if (a[8]) W32(m, a[8], 2); return 0; }
API(RegQueryValueExA) { U char l[4096]; char *v = reg_find(reg_key(a[0]), a[1] ? STR(a[1]) : "", l, sizeof l); if (g_verbose) fprintf(stderr, "registry value %s\\%s: %s\n", reg_key(a[0]), a[1] ? STR(a[1]) : "", v ? "found" : "none"); if (!v) return 2;
    u32 type = 0; int k = 0; sscanf(v, "%u|%n", &type, &k); v += k; u32 n = (u32)strspn(v, "0123456789abcdef")/2; if (a[3]) W32(m, a[3], type);
    if (a[4]) { if (L32(m, a[5]) < n) { W32(m, a[5], n); return 234; } for (u32 j = 0; j < n; j++) { u32 b; sscanf(v + 2*j, "%2x", &b); m[a[4]+j] = (u8)b; } } if (a[5]) W32(m, a[5], n); return 0; }
API(RegSetValueExA) { U char p[1100], q[1110], l[4096], want[600]; snprintf(p, sizeof p, "%s/registry.txt", g_user); snprintf(q, sizeof q, "%s.new", p); snprintf(want, sizeof want, "%s|%s|", reg_key(a[0]), a[1] ? STR(a[1]) : "");
    FILE *i = fopen(p, "r"), *o = fopen(q, "w"); if (!o) return 5; if (i) { while (fgets(l, sizeof l, i)) if (strncasecmp(l, want, strlen(want))) fputs(l, o); fclose(i); }
    fprintf(o, "%s%u|", want, a[3]); for (u32 k = 0; k < a[5] && k < 1900; k++) fprintf(o, "%02x", m[a[4]+k]); fputc('\n', o); int bad = ferror(o); if (fclose(o)) bad = 1; if (bad || !SDL_RenamePath(q, p)) { remove(q); return 5; } return 0; }       /* the old file stays until the new one is whole */
API(MessageBoxA) { U fprintf(stderr, "[message box] %s: %s\n", a[2] ? STR(a[2]) : "", a[1] ? STR(a[1]) : ""); if (g_verbose) report(c); if (!getenv("TOD_HEADLESS")) app_error(a[1] ? STR(a[1]) : ""); return 1; }
API(MessageBoxW) { U char t[1000], h[200]; narrow(m, a[1], t, sizeof t); fprintf(stderr, "[message box] %s: %s\n", narrow(m, a[2], h, sizeof h), t); if (g_verbose) report(c); app_error(t); return 1; }
API(wsprintfA) { U
    char *o = STR(a[0]); const char *f = STR(a[1]); u32 p = c->esp + 12;
    while (*f) {
        if (*f != '%') { *o++ = *f++; continue; }
        char spec[32]; int k = 0; spec[k++] = *f++;
        while (*f && strchr("-+ #0123456789.", *f) && k < 24) spec[k++] = *f++;
        while (*f == 'l' || *f == 'h') f++;
        char t = *f ? *f++ : 0; if (t == '%') { *o++ = '%'; continue; } if (!t) break;
        spec[k++] = t; spec[k] = 0; u32 v = L32(m, p); p += 4;
        o += t == 's' ? sprintf(o, spec, v ? STR(v) : "(null)") : sprintf(o, spec, v);
    }
    *o = 0; return (u32)(o - STR(a[0])); }
u32 api_RaiseException(CPU *c, u8 *m, const u32 *a), api_RtlUnwind(CPU *c, u8 *m, const u32 *a);
API(GetProcAddress) { U if (g_verbose) fprintf(stderr, "GetProcAddress %s\n", a[1] < 0x10000 ? "#" : STR(a[1])); return 0; }

const api kernel_apis[] = {
    E(WaitForSingleObject,2) E(WaitForSingleObjectEx,3) E(WaitForMultipleObjects,4) E(MsgWaitForMultipleObjects,5) E(CreateEventA,4) E(SetEvent,1) E(ResetEvent,1) E(CreateSemaphoreA,4)
    E(ReleaseSemaphore,3) E(CreateMutexA,3) E(ReleaseMutex,1) E(InitializeCriticalSection,1) E(EnterCriticalSection,1) E(LeaveCriticalSection,1) {"DeleteCriticalSection",1,api_ok},
    E(CreateThread,6) E(ResumeThread,1) E(ExitThread,1) E(GetExitCodeProcess,2) E(GetCurrentThreadId,0) E(GetCurrentThread,0) E(GetCurrentProcess,0) E(GetThreadTimes,5) E(Sleep,1)
    {"SetThreadPriority",2,api_one},{"GetThreadPriority",1,api_ok}, E(TlsAlloc,0) E(TlsFree,1) E(TlsGetValue,1) E(TlsSetValue,2) E(InterlockedIncrement,1) E(InterlockedDecrement,1) E(InterlockedExchange,2)
    E(CreateFileA,7) E(ReadFile,5) E(WriteFile,5) E(SetFilePointer,4) E(FlushFileBuffers,1) E(SetEndOfFile,1) E(GetFileSize,2) E(GetFileTime,4) {"SetFileTime",4,api_one},E(CloseHandle,1) E(GetFileAttributesA,1)
    E(CreateDirectoryA,2) E(DeleteFileA,1) E(FindFirstFileA,2) E(FindNextFileA,2) {"FindClose",1,api_CloseHandle},E(GetCurrentDirectoryA,2) E(GetFullPathNameA,4) E(GetDriveTypeA,1) E(GetLogicalDriveStringsA,2)
    E(GetVolumeInformationA,8) E(GetDiskFreeSpaceA,5) E(GetVersion,0) E(GetVersionExA,1) E(GetCommandLineA,0) E(GetStartupInfoA,1) E(GetModuleHandleA,1) E(GetModuleFileNameA,3) E(GetStdHandle,1) E(GetFileType,1)
    E(GetLastError,0) E(SetLastError,1) E(ExitProcess,1) {"TerminateProcess",2,api_ExitProcess},E(GetEnvironmentStrings,0) {"GetEnvironmentStringsW",0,api_ok},{"FreeEnvironmentStringsA",1,api_one},{"FreeEnvironmentStringsW",1,api_one},
    {"SetEnvironmentVariableA",2,api_one},{"SetHandleCount",1,api_same},{"SetStdHandle",2,api_one},E(GetACP,0) {"GetOEMCP",0,api_GetACP},E(GetCPInfo,2) E(MultiByteToWideChar,6) E(WideCharToMultiByte,8)
    E(GetStringTypeW,4) E(GetStringTypeA,5) E(LCMapStringW,6) E(LCMapStringA,6) E(CompareStringA,6) E(HeapCreate,3) {"HeapDestroy",1,api_one},{"GetProcessHeap",0,api_HeapCreate},E(HeapAlloc,3) E(HeapFree,3) E(HeapSize,3) E(HeapReAlloc,4)
    E(VirtualAlloc,4) {"VirtualFree",3,api_one},E(GlobalMemoryStatus,1) {"GlobalLock",1,api_same},{"GlobalUnlock",1,api_one},E(GetTickCount,0) {"timeGetTime",0,api_GetTickCount},E(QueryPerformanceCounter,1) E(QueryPerformanceFrequency,1)
    E(GetLocalTime,1) E(GetSystemTime,1) E(GetSystemTimeAsFileTime,1) E(FileTimeToLocalFileTime,2) {"LocalFileTimeToFileTime",2,api_FileTimeToLocalFileTime},E(FileTimeToSystemTime,2) E(SystemTimeToFileTime,2) E(GetTimeZoneInformation,1)
    {"timeBeginPeriod",1,api_ok},{"timeEndPeriod",1,api_ok},E(timeGetDevCaps,2) E(timeSetEvent,5) E(timeKillEvent,1)
    E(RegOpenKeyExA,5) E(RegCreateKeyExA,9) E(RegQueryValueExA,6) E(RegSetValueExA,6) {"RegCloseKey",1,api_CloseHandle},{"RegDeleteKeyA",2,api_err2},
    {"SetUnhandledExceptionFilter",1,api_ok},{"UnhandledExceptionFilter",1,api_ok},{"IsBadReadPtr",2,api_ok},{"IsBadWritePtr",2,api_ok},{"IsBadCodePtr",1,api_ok},E(RaiseException,4) E(RtlUnwind,4)
    {"LoadLibraryA",1,api_ok},E(GetProcAddress,2) {"GetFileVersionInfoSizeA",2,api_ok},{"GetFileVersionInfoA",4,api_ok},{"VerQueryValueA",4,api_ok},E(MessageBoxA,4) E(MessageBoxW,4) E(GetCommandLineW,0) E(GetModuleHandleW,1) E(GetWindowsDirectoryA,2) {"SetCurrentDirectoryA",1,api_one},
    {"ImmGetContext",1,api_ok},{"ImmReleaseContext",2,api_one},{"ImmGetCompositionStringA",4,api_ok},{"ImmGetCompositionStringW",4,api_ok},      /* no Asian input method */
    E(wsprintfA,-1) {0}
};
typedef struct { const char *dll, *name; const api *a; } thunk;
static thunk thunks[2048]; u32 thunk_count;
u32 thunk_new(const char *cls, const api *f) { thunk *t = &thunks[thunk_count]; t->dll = cls; t->name = f->name ? f->name : "?"; t->a = f->fn ? f : 0; return THUNK_BASE + 16*thunk_count++; }
u32 com_new(const char *cls, const api *ms, int n, u32 data) {
    static struct { const api *ms; u32 vt; } seen[16]; int k = 0; while (seen[k].ms && seen[k].ms != ms) k++;
    if (!seen[k].ms) { seen[k].ms = ms; seen[k].vt = heap_alloc(4*(u32)n, 0); for (int j = 0; j < n; j++) W32(g_mem, seen[k].vt + 4*(u32)j, thunk_new(cls, &ms[j])); }
    u32 o = heap_alloc(16, 1); W32(g_mem, o, seen[k].vt); W32(g_mem, o + 4, data); return o;
}
void thunk_run(CPU *c, u8 *m, u32 idx) {
    thunk *t = &thunks[idx]; const u32 sp = c->esp; u32 a[12]; lock_yield();
    for (int k = 0; k < 12; k++) a[k] = L32(m, sp + 4 + 4*(u32)k);
    if (!t->a) { fprintf(stderr, "\nstopped: %s!%s is not implemented yet (called from %08x, args %x %x %x %x)\n", t->dll, t->name, L32(m, sp), a[0], a[1], a[2], a[3]); report(c); quit(5); }
    if (g_verbose > 1) fprintf(stderr, "[%u] %x %s(%x, %x, %x, %x)", c->id, L32(m, sp), t->name, a[0], a[1], a[2], a[3]);
    u32 r = t->a->fn(c, m, a); if (g_verbose > 1) fprintf(stderr, " = %x\n", r);
    c->eax = r; c->esp = sp + 4 + (t->a->nargs > 0 ? 4*(u32)t->a->nargs : 0);
}
void win32_init(void) {
    const char *v = getenv("RC_VERBOSE"); g_verbose = v ? atoi(v) : 0; mkdir(g_user, 0755);
    for (u32 k = 0; k < rc_import_count; k++) {
        const rc_import *i = &rc_imports[k]; if (i->target) { W32(g_mem, i->iat, i->target); continue; }
        api none = {i->name, 0, 0}; const api *hit = 0, *const all[] = {kernel_apis, user_apis, ddraw_apis, mss_apis, bink_apis, net_apis};
        for (int q = 0; q < 6; q++) for (const api *j = all[q]; j->name; j++) if (!strcmp(j->name, i->name)) hit = j;
        W32(g_mem, i->iat, thunk_new(i->dll, hit ? hit : &none));
    }
}
