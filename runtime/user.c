/* USER32 and GDI32: one window, its messages, keyboard and mouse. */
#include "runtime.h"
#include <SDL3/SDL.h>
#define HWND 0x1234u
static u32 wndproc, longs[64]; static char title[200];
typedef struct { u32 msg, wp, lp, t; } wmsg; static wmsg q[1024]; static unsigned qh, qt; static SDL_SpinLock ql;
/* From any thread. */
void post_msg(u32 msg, u32 wp, u32 lp) {
    SDL_LockSpinlock(&ql);
    if (msg == 0x200 && qt != qh && q[(qt - 1) & 1023].msg == 0x200) qt--;          /* only the last mouse move counts */
    if (qt - qh < 1024) q[qt++ & 1023] = (wmsg){msg, wp, lp, (u32)now_ms()};
    SDL_UnlockSpinlock(&ql); lock_signal();
}
int msgs_waiting(void) { return qh != qt; }
static int next_msg(wmsg *w, int take) { SDL_LockSpinlock(&ql); int r = qh != qt; if (r) { *w = q[qh & 1023]; if (take) qh++; } SDL_UnlockSpinlock(&ql); return r; }
static u32 send(u32 msg, u32 wp, u32 lp) { if (!wndproc) return 0; u32 a[4] = {HWND, msg, wp, lp}; return guest_call(wndproc, 4, a); }
/* Tests: the party changes level as ScriptTriggerStairs::Execute (4287b0) does it. */
char g_go[200];
int g_heal;
void heal(u8 *m) {
    if (g_heal == 5) { m[0x871948] = 1; g_heal = 0; return; }     /* the priest and the blacksmith are there from the start */
    u32 w = L32(m, 0x86e890); if (!w || !(w = L32(m, w + 0x65c8))) return; CPU *c = t_cpu, keep = *c;
    for (u32 k = 0; k < 7; k++) { c->ecx = w; u32 p = guest_call(0x5e44f0, 1, &k), z = 0; if (!p || (m[p + 0x230] & 2) || !(p = L32(m, p + 0x260))) continue;
        static u32 seen[7]; if (seen[k] != p) { seen[k] = p; fprintf(stderr, "character %d: %x stats %x\n", k, c->eax, p); }
        if (g_heal == 4) continue;
        if (g_heal > 1) { for (u32 i = 0xc; i <= 0x18; i += 4) W32(m, p + i, 400); c->ecx = p; guest_call(0x56ad50, 1, &z); }
        W32(m, p + 0xf8, 0x42c80000); W32(m, p + 0xfc, 0x42c80000); }
    *c = keep;
}
void go(u8 *m) {
    char lv[100], pt[60]; int x, y, n = sscanf(g_go, "%99s %d %d", lv, &x, &y); if (n < 3 && sscanf(g_go, "%99s %59s", lv, pt) != 2) { g_go[0] = 0; return; }
    u32 w = L32(m, 0x86e890); if (!w || !L32(m, w + 0x65c8)) return; w = L32(m, w + 0x65d8); if (!w) return; g_go[0] = 0;
    CPU *c = t_cpu; CPU keep = *c; u32 b = heap_alloc(600, 1); 
    for (int k = 0; k < 2; k++) { const char *s = k ? pt : lv; u32 len = k && n == 3 ? 0 : (u32)strlen(s); for (u32 i = 0; i < len; i++) W16(m, b + 100 + (u32)k*250 + 2*i, (u8)s[i]); W16(m, b + 100 + (u32)k*250 + 2*len, 0); W32(m, b + (u32)k*12, 0x7924c8); W32(m, b + (u32)k*12 + 4, b + 100 + (u32)k*250); W32(m, b + (u32)k*12 + 8, len); }
    u32 a[3] = {b}; c->ecx = w; if (!guest_call(0x449340, 1, a)) { fprintf(stderr, "go: no level %s\n", lv); goto end; }
    c->ecx = w; a[0] = b; u32 l = guest_call(0x449420, 1, a); a[0] = b + 12; a[1] = b + 40; c->ecx = l;
    if (n == 3) { W32(m, b + 40, (u32)x); W32(m, b + 44, (u32)y); } else if (!guest_call(0x441670, 2, a)) { fprintf(stderr, "go: no point %s\n", pt); goto end; }
    fprintf(stderr, "go: %s %d %d\n", lv, L32(m, b + 40), L32(m, b + 44)); a[0] = l; a[1] = b + 40; a[2] = 0; c->ecx = L32(m, L32(m, 0x86e890) + 0x65c8); guest_call(0x5e3b60, 3, a);
end: heap_free(b); *c = keep;
}
API(PeekMessageA) { U wmsg w; if (!next_msg(&w, a[4] & 1)) return 0; u32 p = a[0]; W32(m, p, HWND); W32(m, p+4, w.msg); W32(m, p+8, w.wp); W32(m, p+12, w.lp); W32(m, p+16, w.t); int x, y; mouse_pos(&x, &y); W32(m, p+20, (u32)x); W32(m, p+24, (u32)y); return 1; }
API(DispatchMessageA) { U return send(L32(m, a[0]+4), L32(m, a[0]+8), L32(m, a[0]+12)); }
API(PostMessageA) { U post_msg(a[1], a[2], a[3]); return 1; }
API(PostThreadMessageA) { U return 1; }
API(RegisterClassExA) { U wndproc = L32(m, a[0]+8); return 0xc001; }
void screen_size(int *w, int *h); extern int win_w, win_h;
API(CreateWindowExA) { U if ((s32)a[6] > 0) { win_w = (s32)a[6]; win_h = (s32)a[7]; } snprintf(title, sizeof title, "%s", a[2] ? STR(a[2]) : ""); u32 cs = heap_alloc(48, 1); W32(m, cs, a[11]); W32(m, cs+4, a[10]); W32(m, cs+16, (u32)480); W32(m, cs+20, 640); W32(m, cs+32, a[3]);
    if (g_verbose) fprintf(stderr, "window \"%s\" %d x %d\n", title, (s32)a[6], (s32)a[7]);
    if (!send(0x81, 0, cs)) return 0; send(0x83, 0, 0); if ((s32)send(1, 0, cs) == -1) return 0; send(5, 0, 640 | 480 << 16); heap_free(cs); return HWND; }
static void activate(void) { static int done; if (done++) return; send(0x1c, 1, 0); send(6, 1, 0); send(7, 0, 0); }
API(ShowWindow) { U send(0x18, a[1] != 0, 0); activate(); return 1; }
API(DestroyWindow) { U send(2, 0, 0); send(0x82, 0, 0); return 1; }
API(DefWindowProcA) { U switch (a[1]) { case 0x81: return 1; case 0x10: send(2, 0, 0); } return 0; }
API(GetWindowLongA) { U return longs[(a[1] + 32) & 63]; }
API(SetWindowLongA) { U u32 o = longs[(a[1] + 32) & 63]; longs[(a[1] + 32) & 63] = a[2]; if (a[1] == -4u) { o = wndproc; wndproc = a[2]; } return o; }
void screen_size(int *w, int *h);
API(WindowRect) { U int w = win_w, h = win_h; W32(m, a[1], 0); W32(m, a[1]+4, 0); W32(m, a[1]+8, (u32)w); W32(m, a[1]+12, (u32)h); return 1; }
API(GetKeyState) { U int d = key_down(a[0]); return d ? 0xffffff80u : 0; }
API(SetCursorPos) { U mouse_set((s32)a[0], (s32)a[1]); return 1; }
API(GetWindowTextA) { U snprintf(STR(a[1]), a[2], "%s", title); return (u32)strlen(title); }
API(SetWindowTextA) { U snprintf(title, sizeof title, "%s", STR(a[1])); return 1; }
API(handle) { U return 0x2000; }
API(hwnd) { U return HWND; }
API(TextOutA) { U if (g_verbose) fprintf(stderr, "TextOut %.*s\n", (int)a[4], STR(a[3])); return 1; }
const api user_apis[] = { E(PeekMessageA,5) E(DispatchMessageA,1) E(PostMessageA,4) E(PostThreadMessageA,4) E(RegisterClassExA,1) E(CreateWindowExA,12) E(ShowWindow,2) E(DestroyWindow,1) E(DefWindowProcA,4)
    E(GetWindowLongA,2) E(SetWindowLongA,3) E(GetKeyState,1) E(SetCursorPos,2) E(GetWindowTextA,3) E(SetWindowTextA,2) E(TextOutA,5)
    {"SetClassLongA",3,api_ok},{"TranslateMessage",1,api_one},{"LoadIconA",2,api_handle},{"LoadCursorA",2,api_handle},{"SelectObject",2,api_handle},{"SetBkColor",2,api_ok},{"SetTextColor",2,api_ok},
    {"CreateSolidBrush",1,api_handle},{"DeleteObject",1,api_one},{"Rectangle",5,api_one},{"SetDIBitsToDevice",12,api_one},{"UpdateWindow",1,api_one},{"InvalidateRect",3,api_one},
    {"GetWindowRect",2,api_WindowRect},{"GetClientRect",2,api_WindowRect},{"ScreenToClient",2,api_one},{"SetWindowPos",7,api_one},{"MoveWindow",6,api_one},{"IsIconic",1,api_ok},
    {"BringWindowToTop",1,api_one},{"SetForegroundWindow",1,api_one},{"SetActiveWindow",1,api_hwnd},{"SetCapture",1,api_ok},{"ReleaseCapture",0,api_one},{"GetDesktopWindow",0,api_handle},
    {"GetDC",1,api_handle},{"ReleaseDC",2,api_one},{"SetCursor",1,api_ok},{"FindWindowA",2,api_ok},{"FindWindowW",2,api_ok},{"PostMessageW",4,api_PostMessageA},{"RegisterWindowMessageA",1,api_handle},
    {"OpenClipboard",1,api_ok},{"CloseClipboard",0,api_one},{"GetClipboardData",1,api_ok},{0} };
