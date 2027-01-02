/* Guest memory, module loading, dispatch, threads, C++ exceptions, crash reports and entry point. */
#include "runtime.h"
#ifdef __APPLE__
#include <sys/ucontext.h>
#include <dlfcn.h>
#endif
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#ifdef _WIN32
#include <windows.h>
#define STACKTRACE()
#else
#include <sys/mman.h>
#include <signal.h>
#include <execinfo.h>
#include <unistd.h>
#define STACKTRACE() do { void *bt[60]; backtrace_symbols_fd(bt, backtrace(bt, 60), 2); } while (0)
#endif
u8 *g_mem; _Thread_local CPU *t_cpu;
static rc_fn *g_dispatch[8];                    /* per module, indexed by address - base */

u32 mem_map(u32 addr, u32 size) {
    u32 a = addr & ~0x3fffu; u64 e = ((u64)addr + size + 0x3fff) & ~0x3fffull;
#ifdef _WIN32
    if (!VirtualAlloc(g_mem + a, (size_t)(e - a), MEM_COMMIT, PAGE_READWRITE)) { app_error("Out of memory."); _exit(1); }
#else
    if (mprotect(g_mem + a, e - a, PROT_READ|PROT_WRITE)) { perror("mprotect"); _exit(1); }
#endif
    return addr;
}
void report(CPU *c) {
    if (!c) { fprintf(stderr, "(not in game code)\n"); return; }
    fprintf(stderr, "thread %u: eax=%08x ecx=%08x edx=%08x ebx=%08x esp=%08x ebp=%08x esi=%08x edi=%08x\n",
            c->id, c->eax, c->ecx, c->edx, c->ebx, c->esp, c->ebp, c->esi, c->edi);
    fprintf(stderr, "last functions entered:");
    for (u32 k = 40; k; k--) fprintf(stderr, " %x", c->trace[(c->ti - k) & 255]);
    fprintf(stderr, "\nreturn addresses on the stack:");
    for (u32 p = c->esp & ~3u, n = 0; n < 40 && (p & 0xfffff) < 0xffffc && p > 0x1000; p += 4) {
        u32 v = L32(g_mem, p); if (v - 0x401005u < 0x391000u && (g_mem[v-5] == 0xe8 || g_mem[v-6] == 0xff || g_mem[v-2] == 0xff || g_mem[v-3] == 0xff)) { fprintf(stderr, " %x", v); n++; } }
    fprintf(stderr, "\n");
}
_Noreturn void quit(int code) { void quests_end(void); quests_end(); fflush(0); _exit(code); }
_Noreturn void rc_trap(CPU *c, u32 addr, const char *why) {
    fprintf(stderr, "\n*** TRAP at %08x: %s\n", addr, why); report(c); STACKTRACE();
    app_error("The game stopped with an error."); quit(3);
}
#ifdef _WIN32
static LONG WINAPI on_fault(EXCEPTION_POINTERS *x) {
    EXCEPTION_RECORD *r = x->ExceptionRecord; fprintf(stderr, "\n*** exception %08lx at program offset %llx", r->ExceptionCode, (u64)r->ExceptionAddress - (u64)GetModuleHandleW(0));
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
        u64 off = r->ExceptionInformation[1] - (u64)g_mem;
        if (off < (1ull << 32)) fprintf(stderr, ", guest address %08llx", off); else fprintf(stderr, ", address %llx", (u64)r->ExceptionInformation[1]); }
    fprintf(stderr, "\n"); report(t_cpu); app_error("The game stopped with an error."); quit(4);
}
#else
static void on_fault(int sig, siginfo_t *si, void *u) {
    (void)u; intptr_t off = (u8 *)si->si_addr - g_mem;
    fprintf(stderr, "\n*** signal %d, ", sig);
    if (off >= 0 && off < (1ll << 32)) fprintf(stderr, "guest address %08llx\n", (long long)off); else fprintf(stderr, "host address %p\n", si->si_addr);
#if defined __APPLE__ && defined __arm64__
    ucontext_t *x = u; void *at[2] = {(void *)x->uc_mcontext->__ss.__pc, (void *)x->uc_mcontext->__ss.__lr}; Dl_info d;
    for (int k = 0; k < 2; k++) if (dladdr(at[k], &d)) fprintf(stderr, "%s %s + %ld\n", k ? "called from" : "in", d.dli_sname, (long)((char *)at[k] - (char *)d.dli_saddr));
#endif
    report(t_cpu); STACKTRACE(); _exit(4);
}
#endif
void rc_call(CPU *c, u8 *m, u32 addr) {
    for (u32 k = 0; k < rc_module_count; k++) {
        const rc_module *d = &rc_modules[k]; u32 o = addr - d->base;
        if (o >= d->size) continue;
        rc_fn f = g_dispatch[k][o]; if (f) { f(c, m); return; }
        fprintf(stderr, "\nmissed code target %x: add it to extra.txt and retranslate\n", addr);
        rc_trap(c, addr, "indirect call to untranslated code");
    }
    if (addr >= THUNK_BASE && addr < THUNK_BASE + thunk_count*16) { thunk_run(c, m, (addr - THUNK_BASE)/16); return; }
    rc_trap(c, addr, "indirect call outside the program");
}
u32 guest_call(u32 fn, int n, const u32 *args) {
    CPU *c = t_cpu; u8 *m = g_mem;
    for (int k = n; k--;) PUSH(args[k]);
    PUSH(0xdeadbeefu); rc_call(c, m, fn); return c->eax;
}
u32 guest_cdecl(u32 fn, int n, const u32 *args) { u32 r = guest_call(fn, n, args); t_cpu->esp += 4*(u32)n; return r; }
double rc_ld80(const u8 *m, u32 a) {
    u64 f = L64(m, a); u16 e = L16(m, a + 8);
    double v = (e & 0x7fff) || f ? ldexp((double)f, (e & 0x7fff) - 16383 - 63) : 0.0;
    return e >> 15 ? -v : v;
}
void rc_st80(u8 *m, u32 a, double v) {
    int e = 0; double x = frexp(fabs(v), &e); u64 f = x ? (u64)ldexp(x, 64) : 0;
    W64(m, a, f); W16(m, a + 8, (u16)((x ? e + 16382 : 0) | (signbit(v) ? 0x8000 : 0)));
}

/* ---- the lock: tickets, so threads take turns */
static SDL_Mutex *mu; static SDL_Condition *turn_c, *sig_c; static u32 ticket, serving, gen; static u64 since;
void lock_enter(void) {
    SDL_LockMutex(mu); u32 t = ticket++; while (serving != t) SDL_WaitCondition(turn_c, mu);
    since = SDL_GetTicksNS(); SDL_UnlockMutex(mu);
}
void lock_leave(void) { SDL_LockMutex(mu); serving++; SDL_BroadcastCondition(turn_c); SDL_UnlockMutex(mu); }
/* Called at every API call: after 1 ms, give waiting threads their turn. */
void lock_yield(void) { if (ticket - serving > 1 && SDL_GetTicksNS() - since > 1000000) { lock_leave(); lock_enter(); } }
void lock_signal(void) { SDL_LockMutex(mu); gen++; SDL_BroadcastCondition(sig_c); SDL_UnlockMutex(mu); }
void lock_wait(u64 until) {
    SDL_LockMutex(mu); u32 g = gen; serving++; SDL_BroadcastCondition(turn_c);
    /* Window messages arrive without the lock and can slip in before this point: never sleep long without another look. */
    if (gen == g) { u64 t = now_us(), d = t >= until ? 0 : (until - t + 999)/1000; if (d) SDL_WaitConditionTimeout(sig_c, mu, d > 10 ? 10 : (Sint32)d); }
    SDL_UnlockMutex(mu); lock_enter();
}
static CPU *new_cpu(u32 stack) {
    static u32 n; CPU *c = calloc(1, sizeof *c); c->id = ++n;
    u32 top = STACK_TOP, size = 0x100000; if (n > 1) { if (stack < size) stack = size; size = (stack + 0xffff) & ~0xffffu; static u32 next = THREADS; top = (next += size + 0x10000) - 0x10000; }
    mem_map(top - size, size); u32 teb = 0x7ffd0000u - n*0x4000; mem_map(teb, 0x1000);
    c->esp = top - 64; c->fs = teb; c->fcw = 0x27f;
    W32(g_mem, teb, 0xffffffffu); W32(g_mem, teb + 4, top); W32(g_mem, teb + 8, top - size); W32(g_mem, teb + 0x18, teb); W32(g_mem, teb + 0x24, c->id);
    return c;
}
void host_attach(void) { if (!t_cpu) t_cpu = new_cpu(0); }
typedef struct { CPU *c; u32 start, arg; } start;
void thread_ended(CPU *c, u32 code);            /* kernel.c */
int thread_ready(CPU *c);
static int SDLCALL run_thread(void *p) {
    start s = *(start *)p; free(p); t_cpu = s.c; lock_enter();
    while (!thread_ready(s.c)) lock_wait(~0ull);        /* created suspended */
    u32 r = guest_call(s.start, 1, &s.arg); thread_ended(s.c, r); lock_leave(); return 0;
}
static void host_thread(SDL_ThreadFunction fn, void *arg, const char *name) {
    SDL_PropertiesID p = SDL_CreateProperties(); SDL_SetPointerProperty(p, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)fn);
    SDL_SetPointerProperty(p, SDL_PROP_THREAD_CREATE_USERDATA_POINTER, arg); SDL_SetStringProperty(p, SDL_PROP_THREAD_CREATE_NAME_STRING, name);
    SDL_SetNumberProperty(p, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, 64 << 20); SDL_DetachThread(SDL_CreateThreadWithProperties(p)); SDL_DestroyProperties(p);
}
CPU *thread_cpu(u32 stack) { return new_cpu(stack); }
void thread_start(CPU *c, u32 fn, u32 arg) { start *s = malloc(sizeof *s); s->c = c; s->start = fn; s->arg = arg; host_thread(run_thread, s, "guest"); }

/* ---- Structured exceptions, as the Visual C++ runtime uses them for throw and catch */
_Noreturn void rc_resume(CPU *c, u32 target, u32 frame) {
    rc_try *t = c->tries; while (t && t->esp <= frame) t = t->prev;
    if (!t) rc_trap(c, target, "no function to continue in after a catch");
    c->tries = t; c->resume = target; c->esp = L32(g_mem, frame - 4); c->ebp = frame + 12;
    rc_longjmp(t->jb);
}
static u32 call_handler(CPU *c, u8 *m, u32 rec, u32 frame, u32 ctx) {
    u32 a[4] = {rec, frame, ctx, 0}; u32 b = c->ebx, s = c->esi, d = c->edi, p = c->ebp;
    u32 r = guest_cdecl(L32(m, frame + 4), 4, a); c->ebx = b; c->esi = s; c->edi = d; c->ebp = p; return r;
}
u32 api_RaiseException(CPU *c, u8 *m, const u32 *a) {
    u32 sp = c->esp, ctx = (c->esp - 0x300) & ~15u, rec = ctx - 0x60, n = a[2] > 15 ? 15 : a[2];
    memset(m + ctx, 0, 0x2cc); memset(m + rec, 0, 0x50); W32(m, rec, a[0]); W32(m, rec + 4, a[1]); W32(m, rec + 12, L32(m, sp)); W32(m, rec + 16, n);
    for (u32 k = 0; k < n; k++) W32(m, rec + 20 + 4*k, L32(m, a[3] + 4*k));
    const char *type = "";
    if (a[0] == 0xe06d7363u && n >= 3 && a[3] && L32(m, a[3] + 8)) type = STR(L32(m, L32(m, L32(m, L32(m, a[3] + 8) + 12) + 4) + 4) + 8);
    if (g_verbose) { fprintf(stderr, "exception %x %s\n", a[0], type); if (g_verbose > 2) report(c); }
    c->esp = rec - 16;
    for (u32 f = L32(m, c->fs); f != 0xffffffffu; f = L32(m, f)) if (!call_handler(c, m, rec, f, ctx)) { c->esp = sp; return 0; }
    c->esp = sp; fprintf(stderr, "\nuncaught exception %x %s\n", a[0], type); rc_trap(c, L32(m, sp), "uncaught exception");
}
u32 api_RtlUnwind(CPU *c, u8 *m, const u32 *a) {
    u32 sp = c->esp, rec = a[2], ctx = (c->esp - 0x300) & ~15u; memset(m + ctx, 0, 0x2cc);
    if (!rec) { rec = ctx - 0x60; memset(m + rec, 0, 0x50); W32(m, rec, 0xc0000027u); }
    c->esp = ctx - 0x80; W32(m, rec + 4, L32(m, rec + 4) | (a[0] ? 2 : 6));
    for (u32 f; (f = L32(m, c->fs)) != a[0] && f != 0xffffffffu;) { u32 next = L32(m, f); call_handler(c, m, rec, f, ctx); W32(m, c->fs, next); }
    c->esp = sp; return a[3];
}

static void load(u32 k) {
    const rc_module *d = &rc_modules[k]; char p[1400]; if (!find_guest(d->file, p)) { app_error("The game's files were not found."); exit(1); }
    FILE *f = fopen(p, "rb"); static u8 hdr[4096]; u8 *b = g_mem + d->base; fread(hdr, 1, sizeof hdr, f);
    u32 pe = L32(hdr, 0x3c), n = L16(hdr, pe + 6), opt = pe + 24, sec = opt + L16(hdr, pe + 20); mem_map(d->base, d->size); memcpy(b, hdr, sizeof hdr);
    for (u32 j = 0; j < n; j++, sec += 40) {
        u32 va = L32(hdr, sec+12), rs = L32(hdr, sec+16), rp = L32(hdr, sec+20); if (va + rs > d->size) rs = d->size - va;
        fseek(f, rp, SEEK_SET); fread(b + va, 1, rs, f); }
    fclose(f);
    u32 delta = d->base - L32(hdr, opt + 28), q = L32(hdr, opt + 136), e = q + L32(hdr, opt + 140);
    if (delta) while (q < e) { u32 pg = L32(b, q), sz = L32(b, q + 4); if (!sz) break;
        for (u32 j = q + 8; j < q + sz; j += 2) { u16 v = L16(b, j); if (v >> 12 == 3) W32(b, pg + (v & 0xfff), L32(b, pg + (v & 0xfff)) + delta); } q += sz; }
    g_dispatch[k] = calloc(d->size, sizeof(rc_fn));
    for (u32 j = 0; j < rc_entry_count; j++) if (rc_entries[j].addr - d->base < d->size) g_dispatch[k][rc_entries[j].addr - d->base] = rc_entries[j].fn;
}
void runtime_init(void) {
#ifdef _WIN32
    g_mem = VirtualAlloc(0, 1ull << 32, MEM_RESERVE, PAGE_NOACCESS); if (!g_mem) { app_error("Could not reserve memory. 64-bit Windows is needed."); exit(1); }
    SetUnhandledExceptionFilter(on_fault);
#else
    g_mem = mmap(0, 1ull << 32, PROT_NONE, MAP_PRIVATE|MAP_ANON|MAP_NORESERVE, -1, 0); if (g_mem == MAP_FAILED) { perror("mmap"); exit(1); }
    static u8 alt[1 << 16]; stack_t ss = {.ss_sp = alt, .ss_size = sizeof alt}; sigaltstack(&ss, 0);
    struct sigaction sa = {0}; sa.sa_sigaction = on_fault; sa.sa_flags = SA_SIGINFO|SA_ONSTACK; sigaction(SIGSEGV, &sa, 0); sigaction(SIGBUS, &sa, 0); signal(SIGPIPE, SIG_IGN);       /* another player is gone: send() says so */
#endif
    for (u32 k = 0; k < rc_module_count; k++) load(k);
    mu = SDL_CreateMutex(); turn_c = SDL_CreateCondition(); sig_c = SDL_CreateCondition();
    win32_init();
}
static int SDLCALL guest(void *p) {
    (void)p; t_cpu = new_cpu(0); lock_enter(); CPU *c = t_cpu; u8 *m = g_mem;
    for (u32 k = rc_module_count; --k;) { u32 a[3] = {rc_modules[k].base, 1, 1}; if (!guest_call(rc_modules[k].entry, 3, a)) fprintf(stderr, "%s did not start\n", rc_modules[k].file); }
    PUSH(0xdeadbeefu); rc_call(c, m, rc_modules[0].entry); quit(0);
}
void guest_main(void) { host_thread(guest, 0, "game"); }
int lot_merge(const char *in, const char *folder, const char *out);
/* TOD_LOG names the log. The last runs' stay beside it: throne.log is this run's, throne.1.log the one before, up to throne.5.log. */
static void open_log(int fresh) {
    const char *log = getenv("TOD_LOG"); if (!log || !*log) return;
    if (fresh) { size_t n = strlen(log); const char *dot = n > 4 && !strcmp(log + n - 4, ".log") ? log + n - 4 : log + n; char a[1200], b[1200];
        for (int k = 5; k; k--) { snprintf(b, sizeof b, "%.*s.%d%s", (int)(dot - log), log, k, dot); if (k > 1) snprintf(a, sizeof a, "%.*s.%d%s", (int)(dot - log), log, k - 1, dot); else snprintf(a, sizeof a, "%s", log);
            SDL_PathInfo i; if (SDL_GetPathInfo(a, &i) && i.size) SDL_RenamePath(a, b); } }        /* replaces the older one */
    if (freopen(log, fresh ? "w" : "a", stderr)) setvbuf(stderr, 0, _IONBF, 0);        /* a Windows program has no stderr of its own */
}
/* The launchers' helpers (--art, --pads) end with the launcher: it holds the other end of their input. */
static int SDLCALL parent(void *x) {
    (void)x; char b[16];
#ifdef _WIN32
    DWORD n; while (ReadFile(GetStdHandle(STD_INPUT_HANDLE), b, sizeof b, &n, 0) && n) {} ExitProcess(0);
#else
    while (read(0, b, sizeof b) > 0) {} _exit(0);
#endif
    return 0;
}
static void helper(void) { SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1"); SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1"); if (getenv("TOD_PARENT")) SDL_DetachThread(SDL_CreateThread(parent, "parent", 0)); }
int pad_list(void);
int art_make(const char *game, const char *out, const char *model);
int main(int argc, char **argv) {
    if (argc == 5 && !strcmp(argv[1], "--art")) { helper(); open_log(0); return art_make(argv[2], argv[3], argv[4]); }
    if (argc == 2 && !strcmp(argv[1], "--pads")) { helper(); return pad_list(); }
    int merge = argc == 5 && !strcmp(argv[1], "--merge"); open_log(!merge);
    if (merge) return lot_merge(argv[2], argv[3], argv[4]);
    const char *g = argc > 1 ? argv[1] : getenv("TOD_GAME"), *u = getenv("TOD_USER");
    if (!g) { fprintf(stderr, "usage: throne GAMEFOLDER\n"); return 1; }
    snprintf(g_game, sizeof g_game, "%s", g); snprintf(g_user, sizeof g_user, "%s", u ? u : "userdata");
    runtime_init(); video_main(); return 0;
}
