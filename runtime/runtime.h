#pragma once
#include "image.h"
#include <stdio.h>
#include <stdlib.h>
#define THUNK_BASE 0xf0000000u
#define STACK_TOP  0x00200000u          /* main thread; the others' stacks are at THREADS */
#define HEAP_LO    0x12000000u
#define HEAP_HI    0x60000000u
#define VIRT_LO    0x60000000u
#define THREADS    0x78000000u
extern u8 *g_mem; extern int g_verbose;
extern _Thread_local CPU *t_cpu;                    /* this thread's CPU; null in host-only threads */
u32 mem_map(u32 addr, u32 size);
void report(CPU *c);
u32 guest_call(u32 fn, int n, const u32 *args);     /* stdcall */
u32 guest_cdecl(u32 fn, int n, const u32 *args);
void thunk_run(CPU *c, u8 *m, u32 idx); extern u32 thunk_count;
void win32_init(void);
void runtime_init(void);
void guest_main(void);
u32 heap_alloc(u32 size, int zero); void heap_free(u32 p); u32 heap_size(u32 p);
_Noreturn void quit(int code);

/* ---- threads: one at a time runs guest code, holding the lock */
void lock_enter(void), lock_leave(void), lock_yield(void);
void lock_signal(void);                             /* something others may wait for has changed (lock held) */
void lock_wait(u64 until_us);                       /* let others run until lock_signal or the time (~0: no limit) */
CPU *thread_cpu(u32 stack); void thread_start(CPU *c, u32 fn, u32 arg);
void host_attach(void);                             /* give this host thread a guest CPU, for callbacks */

/* ---- API tables, one per runtime file; nargs is the number of stdcall dwords popped (-1: cdecl) */
typedef u32 (*api_fn)(CPU *c, u8 *m, const u32 *a);
typedef struct { const char *name; int nargs; api_fn fn; } api;
extern const api kernel_apis[], user_apis[], ddraw_apis[], mss_apis[], bink_apis[], net_apis[];     /* end with a null name */
u32 com_new(const char *cls, const api *methods, int n, u32 data);  /* new guest COM object; data is at +4 */
u32 thunk_new(const char *cls, const api *f);       /* address guest code can call */
#define API(n) static u32 api_##n(CPU *c, u8 *m, const u32 *a)
#define E(n,k) {#n, k, api_##n},
#define U (void)c;(void)m;(void)a;
u32 api_ok(CPU *c, u8 *m, const u32 *a), api_one(CPU *c, u8 *m, const u32 *a), api_qi(CPU *c, u8 *m, const u32 *a);
#define STR(p) ((char *)(g_mem + (p)))
u64 now_us(void); static inline u64 now_ms(void) { return now_us()/1000; }

/* ---- files */
extern char g_game[1024], g_user[1024];             /* the game folder (only read) and the folder for saves and settings */
FILE *open_guest(const char *win, int write);
FILE *handle_file(u32 h);                           /* the C file behind a guest handle, or null */
int find_guest(const char *win, char *out);

/* ---- video.c: window, input and pictures, on the program's first thread */
void video_main(void);
void video_frame(const u8 *bits, int w, int h, int pitch);          /* a finished RGB565 picture */
void post_msg(u32 msg, u32 wp, u32 lp);
int key_down(u32 vk); void mouse_pos(int *x, int *y); void mouse_set(int x, int y);
void app_error(const char *msg);
