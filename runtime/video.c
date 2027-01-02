/* The window on the program's first thread: shows finished pictures, collects keyboard and mouse. */
#include "runtime.h"
#include "scene.h"
#include "gpu.h"
static SDL_Window *win; static int headless, gpu;
static SDL_Mutex *fm; static u16 *frame; static int fw = 640, fh = 480; static u32 frames, shown; static u64 lastscene; static u32 plain; static _Atomic int wide;     /* the world is shown: the mouse may leave the 800 pixels */
static _Atomic int mx, my, hx; /* hx: on the wide screen */ static _Atomic u8 vkey[256];
void sps_report(void); void clock_speed(double v); void test_ended(void);
void video_frame(const u8 *bits, int w, int h, int pitch) {
    SDL_LockMutex(fm); if (!frame || w != fw || h != fh) { free(frame); frame = malloc((size_t)(w*h*2)); fw = w; fh = h; }
    for (int y = 0; y < h; y++) memcpy(frame + y*w, bits + y*pitch, (size_t)w*2);
    frames++; int p = scene_publish(); if (p) { lastscene = SDL_GetTicks(); wide = p > 1; plain = 0; } else plain++; SDL_UnlockMutex(fm);
}
int key_down(u32 vk) { return vk < 256 && vkey[vk]; }
void mouse_pos(int *x, int *y) { *x = mx; *y = my; }
static void mouse_move(int x, int y) { int e = wide ? g_ext : 0; hx = x < -e ? -e : x >= fw + e ? fw + e - 1 : x; my = y < 0 ? 0 : y >= fh ? fh - 1 : y; mx = wide ? scene_mouse((float)hx, (float)my) : hx; }
static u32 mk(void) { return (u32)(vkey[1] | vkey[2]*2 | (vkey[16] ? 4 : 0) | (vkey[17] ? 8 : 0) | (vkey[4] ? 16 : 0)); }
static u32 at(void) { return (u32)(mx & 0xffff) | (u32)my << 16; }
void mouse_set(int x, int y) { mouse_move(x, y); }
static void button(int b, int down, int twice) { static const u32 vk[] = {0, 1, 4, 2}, msg[] = {0, 0x201, 0x207, 0x204}; if (b < 1 || b > 3) return; vkey[vk[b]] = (u8)down; post_msg(msg[b] + (down ? twice ? 2 : 0 : 1), mk(), at()); }
static const struct { u8 vk; SDL_Scancode sc; } vks[] = { {8,SDL_SCANCODE_BACKSPACE},{9,SDL_SCANCODE_TAB},{13,SDL_SCANCODE_RETURN},{13,SDL_SCANCODE_KP_ENTER},{16,SDL_SCANCODE_LSHIFT},{16,SDL_SCANCODE_RSHIFT},
    {17,SDL_SCANCODE_LCTRL},{17,SDL_SCANCODE_RCTRL},{18,SDL_SCANCODE_LALT},{18,SDL_SCANCODE_RALT},{19,SDL_SCANCODE_PAUSE},{20,SDL_SCANCODE_CAPSLOCK},{27,SDL_SCANCODE_ESCAPE},{32,SDL_SCANCODE_SPACE},{33,SDL_SCANCODE_PAGEUP},{34,SDL_SCANCODE_PAGEDOWN},
    {35,SDL_SCANCODE_END},{36,SDL_SCANCODE_HOME},{37,SDL_SCANCODE_LEFT},{38,SDL_SCANCODE_UP},{39,SDL_SCANCODE_RIGHT},{40,SDL_SCANCODE_DOWN},{45,SDL_SCANCODE_INSERT},{46,SDL_SCANCODE_DELETE},
    {0x6a,SDL_SCANCODE_KP_MULTIPLY},{0x6b,SDL_SCANCODE_KP_PLUS},{0x6d,SDL_SCANCODE_KP_MINUS},{0x6e,SDL_SCANCODE_KP_PERIOD},{0x6f,SDL_SCANCODE_KP_DIVIDE},{0x60,SDL_SCANCODE_KP_0} };
static u32 to_vk(SDL_Scancode sc, SDL_Keycode k) {
    for (unsigned j = 0; j < sizeof vks/sizeof *vks; j++) if (vks[j].sc == sc) return vks[j].vk;
    if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12) return 0x70 + sc - SDL_SCANCODE_F1;
    if (sc >= SDL_SCANCODE_KP_1 && sc <= SDL_SCANCODE_KP_9) return 0x61 + sc - SDL_SCANCODE_KP_1;
    if (k >= 'a' && k <= 'z') return k - 32;                /* letters by layout, digits by place */
    if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9) return (u32)('1' + sc - SDL_SCANCODE_1);
    if (sc == SDL_SCANCODE_0) return '0';
    static const u8 oem[][2] = {{';',0xba},{'=',0xbb},{',',0xbc},{'-',0xbd},{'.',0xbe},{'/',0xbf},{'`',0xc0},{'[',0xdb},{'\\',0xdc},{']',0xdd},{'\'',0xde}};
    for (unsigned j = 0; j < sizeof oem/2; j++) if (oem[j][0] == k) return oem[j][1];
    return 0;
}
/* The PC keyboard's scan code (+ 0x100: extended key): the game's key bindings (1.2.18) go by it. */
static u32 scan(SDL_Scancode sc) {
    static const u8 letters[26] = {0x1e,0x30,0x2e,0x20,0x12,0x21,0x22,0x23,0x17,0x24,0x25,0x26,0x32,0x31,0x18,0x19,0x10,0x13,0x1f,0x14,0x16,0x2f,0x11,0x2d,0x15,0x2c}, pad[10] = {0x4f,0x50,0x51,0x4b,0x4c,0x4d,0x47,0x48,0x49,0x52};
    static const struct { SDL_Scancode sc; u16 v; } o[] = { {SDL_SCANCODE_0,0x0b},{SDL_SCANCODE_RETURN,0x1c},{SDL_SCANCODE_ESCAPE,1},{SDL_SCANCODE_BACKSPACE,0x0e},{SDL_SCANCODE_TAB,0x0f},{SDL_SCANCODE_SPACE,0x39},{SDL_SCANCODE_MINUS,0x0c},{SDL_SCANCODE_EQUALS,0x0d},
        {SDL_SCANCODE_LEFTBRACKET,0x1a},{SDL_SCANCODE_RIGHTBRACKET,0x1b},{SDL_SCANCODE_BACKSLASH,0x2b},{SDL_SCANCODE_NONUSHASH,0x2b},{SDL_SCANCODE_SEMICOLON,0x27},{SDL_SCANCODE_APOSTROPHE,0x28},{SDL_SCANCODE_GRAVE,0x29},{SDL_SCANCODE_NONUSBACKSLASH,0x56},{SDL_SCANCODE_COMMA,0x33},
        {SDL_SCANCODE_PERIOD,0x34},{SDL_SCANCODE_SLASH,0x35},{SDL_SCANCODE_CAPSLOCK,0x3a},{SDL_SCANCODE_F11,0x57},{SDL_SCANCODE_F12,0x58},{SDL_SCANCODE_PRINTSCREEN,0x137},{SDL_SCANCODE_SCROLLLOCK,0x46},{SDL_SCANCODE_PAUSE,0x45},{SDL_SCANCODE_INSERT,0x152},{SDL_SCANCODE_HOME,0x147},
        {SDL_SCANCODE_PAGEUP,0x149},{SDL_SCANCODE_DELETE,0x153},{SDL_SCANCODE_END,0x14f},{SDL_SCANCODE_PAGEDOWN,0x151},{SDL_SCANCODE_RIGHT,0x14d},{SDL_SCANCODE_LEFT,0x14b},{SDL_SCANCODE_DOWN,0x150},{SDL_SCANCODE_UP,0x148},{SDL_SCANCODE_NUMLOCKCLEAR,0x145},{SDL_SCANCODE_KP_DIVIDE,0x135},
        {SDL_SCANCODE_KP_MULTIPLY,0x37},{SDL_SCANCODE_KP_MINUS,0x4a},{SDL_SCANCODE_KP_PLUS,0x4e},{SDL_SCANCODE_KP_ENTER,0x11c},{SDL_SCANCODE_KP_PERIOD,0x53},{SDL_SCANCODE_LCTRL,0x1d},{SDL_SCANCODE_LSHIFT,0x2a},{SDL_SCANCODE_LALT,0x38},{SDL_SCANCODE_RCTRL,0x11d},{SDL_SCANCODE_RSHIFT,0x36},{SDL_SCANCODE_RALT,0x138} };
    if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) return letters[sc - SDL_SCANCODE_A]; if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9) return 2 + sc - SDL_SCANCODE_1; if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F10) return 0x3b + sc - SDL_SCANCODE_F1;
    if (sc >= SDL_SCANCODE_KP_1 && sc <= SDL_SCANCODE_KP_0) return pad[sc - SDL_SCANCODE_KP_1]; for (unsigned k = 0; k < sizeof o/sizeof *o; k++) if (o[k].sc == sc) return o[k].v; return 0;
}
/* sn: the scan code, or 0 for the one the key went down with */
static void key(u32 vk, u32 sn, int down, int repeat) { static u16 last[256]; if (!vk || vk > 255) return; if (sn) last[vk] = (u16)sn; else sn = last[vk]; vkey[vk] = (u8)down; post_msg((vk == 18 ? 0x104 : 0x100) + !down, vk, (down ? 1u | (u32)repeat << 30 : 0xc0000001u) | sn << 16); if (down && (vk == 8 || vk == 9 || vk == 13 || vk == 27)) post_msg(0x102, vk, 1 | sn << 16); }
static float fx = -10000, fy;              /* the mouse between pixels */
static void at_window(float x, float y) { int w, h; SDL_GetWindowSize(win, &w, &h); float s, ox, oy; gpu_view(w, h, &s, &ox, &oy); fx = (x - ox)/s; fy = (y - oy)/s; mouse_move((int)floorf(fx), (int)floorf(fy)); }
/* for the controller (pad.c) */
int pad_view(void) { return !wide ? 0 : g_panels ? 1 : 2; }
void pad_place(float x, float y) { float e = wide ? SDL_min((float)g_ext, g_vis) : 0; fx = SDL_clamp(x, -e, (float)fw + e - 1); fy = SDL_clamp(y, 0, (float)fh - 1); mouse_move((int)floorf(fx), (int)floorf(fy)); post_msg(0x200, mk(), at()); }
void pad_at(float *x, float *y) { *x = fx; *y = fy; if (fx < -5000) { *x = (float)fw/2; *y = 0; } }
void pad_move(float dx, float dy) { if (fx < -5000) { fx = (float)fw/2; fy = (float)fh/2; } pad_place(fx + dx, fy + dy); }
void pad_button(int b, int down) { static u64 when; static float ox, oy; int twice = 0; if (b == 1 && down) { u64 t = SDL_GetTicks(); twice = t - when < 400 && fabsf(fx - ox) + fabsf(fy - oy) < 6; when = twice ? 0 : t; ox = fx; oy = fy; } button(b, down, twice); }
void pad_key(SDL_Scancode sc, int down) { SDL_Keycode k = SDL_GetKeyFromScancode(sc, 0, false); if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) k = 'a' + sc - SDL_SCANCODE_A; key(to_vk(sc, k), scan(sc), down, 0); if (down && k >= 32 && k < 127) post_msg(0x102, k, 1); }
void pad_char(int ch) { if (ch == 8) { key(8, 0x0e, 1, 0); key(8, 0x0e, 0, 0); } else post_msg(0x102, (u32)ch, 1); }
static void event(SDL_Event *e) {
    switch (e->type) {
        case SDL_EVENT_QUIT: quit(0);
        case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP:
            if (e->key.down && e->key.key == SDLK_RETURN && (e->key.mod & SDL_KMOD_ALT)) { if (!e->key.repeat) SDL_SetWindowFullscreen(win, !(SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN)); break; }
            key(to_vk(e->key.scancode, e->key.key), scan(e->key.scancode), e->key.down, e->key.repeat); break;
        case SDL_EVENT_TEXT_INPUT: for (const char *t = e->text.text; *t;) { Uint32 ch = SDL_StepUTF8(&t, 0); if (ch >= 32 && ch < 256) post_msg(0x102, ch, 1); } break;
        case SDL_EVENT_MOUSE_MOTION: at_window(e->motion.x, e->motion.y); post_msg(0x200, mk(), at()); break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: at_window(e->button.x, e->button.y); button(e->button.button, e->button.down, e->button.clicks == 2); break;
        case SDL_EVENT_MOUSE_WHEEL: post_msg(0x20a, (u32)(int)(e->wheel.y*120) << 16 | mk(), at()); break;
        case SDL_EVENT_WINDOW_FOCUS_LOST: pad_release(); for (int k = 0; k < 256; k++) if (vkey[k]) { if (k > 4) key((u32)k, 0, 0, 0); vkey[k] = 0; } break;
        default: pad_event(e);
    }
}
static void refresh(void) { SDL_LockMutex(fm); if (!plain) shown = frames;        /* a film, a loading screen; but a single picture after a short stall would flash up in the old shape */
    if (frame && shown != frames && SDL_GetTicks() - lastscene > (plain > 2 ? 200 : 700)) { gpu_soft(frame, fw, fh); shown = frames; } SDL_UnlockMutex(fm); }
static void test_size(int *w, int *h) { const char *e = getenv("RC_SIZE"); if (!e || sscanf(e, "%dx%d", w, h) != 2) *w = 1600, *h = 900; }
static void save(const char *p) {
    int both = getenv("RC_BOTH") != 0; if (both) SDL_LockMutex(fm);        /* both pictures from the same moment */
    if (gpu) { int sw, sh; test_size(&sw, &sh); refresh(); gpu_shot(p, sw, sh, (float)hx, (float)my); if (!both) return; static char q[700]; snprintf(q, sizeof q, "%.*s-soft.png", (int)strlen(p) - 4, p); p = q; }
    SDL_LockMutex(fm); SDL_Surface *s = frame ? SDL_CreateSurfaceFrom(fw, fh, SDL_PIXELFORMAT_RGB565, frame, fw*2) : 0;
    if (s) { SDL_Surface *t = SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGB24); if (!SDL_SavePNG(t, p)) fprintf(stderr, "ctl: %s\n", SDL_GetError()); SDL_DestroySurface(t); SDL_DestroySurface(s); } else fprintf(stderr, "ctl: no picture yet\n");
    SDL_UnlockMutex(fm);
    if (both) SDL_UnlockMutex(fm);
}
/* Tests: RC_CTL=file, lines appended to the file are carried out in order: shot PNG | key NAME [ms] | text WORDS | move X Y | click X Y [button] | down/up X Y [button]
   | go LEVEL POINT, go LEVEL X Y (moves the party there, 1.2.18 only) | heal 1 (full health and ki in every tick), heal 2 (and top attributes) | wait ms | speed N | peek ADDR | poke ADDR VAL | bench LINES (600 pictures of that height, timed) | slow N | versus NAME (the shader with and without short cuts) | burst NAME (one step of the game as five pictures, NAME-0.png to NAME-4.png) | moment T (0 to 1 between two steps, -1: as time goes) | say WORDS | items [how many pictures] | stack | quit */
int g_items;                            /* the next pictures' parts, except the world, go to the log */
/* pad BUTTON 0|1, stick l|r X Y, trigger l|r V (percent): a made-up controller */
static SDL_Joystick *test_pad;
static void make_pad(void) { if (test_pad) return; SDL_VirtualJoystickDesc d; SDL_INIT_INTERFACE(&d); d.type = SDL_JOYSTICK_TYPE_GAMEPAD; d.naxes = SDL_GAMEPAD_AXIS_COUNT; d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT; d.name = "Test pad"; test_pad = SDL_OpenJoystick(SDL_AttachVirtualJoystick(&d)); if (!test_pad) fprintf(stderr, "ctl: %s\n", SDL_GetError());
    SDL_SetJoystickVirtualAxis(test_pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768); SDL_SetJoystickVirtualAxis(test_pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768); }
static u64 until, key_up; static u32 key_vk;
static void control(void) {
    static const char *path; static long pos; if (!path) path = getenv("RC_CTL"); if (!path) return;
    u64 t = SDL_GetTicks(); if (key_vk && t >= key_up) { key(key_vk, 0, 0, 0); key_vk = 0; } if (t < until) return;
    FILE *f = fopen(path, "rb"); if (!f) return; fseek(f, pos, SEEK_SET); char l[600], s[500]; int x, y, n = 1; double v; u32 p, w;
    while (t >= until && !key_vk && fgets(l, sizeof l, f) && strchr(l, '\n')) { pos = ftell(f); s[0] = 0; n = 1; x = 100;
        if (sscanf(l, "key %499s %d", s, &x) >= 1) { for (char *q = s; *q; q++) if (*q == '_') *q = ' '; SDL_Scancode sc = SDL_GetScancodeFromName(s);
            if (sc) { SDL_Keycode k = SDL_GetKeyFromScancode(sc, 0, false); key_vk = to_vk(sc, k); key(key_vk, scan(sc), 1, 0); if (k > 32 && k < 127) post_msg(0x102, k, 1); key_up = t + (u64)x; } else fprintf(stderr, "ctl: no key %s\n", s); }
        else if (!strncmp(l, "text ", 5)) { for (char *q = l + 5; *q && *q != '\n'; q++) post_msg(0x102, (u8)*q, 1); }
        else if (sscanf(l, "shot %499s", s) == 1) save(s);
        else if (sscanf(l, "move %d %d", &x, &y) == 2) { mouse_move(x, y); post_msg(0x200, mk(), at()); }
        else if (sscanf(l, "click %d %d %d", &x, &y, &n) >= 2) { mouse_move(x, y); post_msg(0x200, mk(), at()); button(n, 1, 0); button(n, 0, 0); }
        else if (sscanf(l, "down %d %d %d", &x, &y, &n) >= 2) { mouse_move(x, y); post_msg(0x200, mk(), at()); button(n, 1, 0); }
        else if (sscanf(l, "up %d %d %d", &x, &y, &n) >= 2) { mouse_move(x, y); post_msg(0x200, mk(), at()); button(n, 0, 0); }
        else if (sscanf(l, "wait %d", &x) == 1) until = t + (u64)x;
        else if (sscanf(l, "speed %lf", &v) == 1 && v > 0) clock_speed(v);
        else if (sscanf(l, "peek %x", &p) == 1) fprintf(stderr, "peek %x = %x\n", p, L32(g_mem, p));
        else if (sscanf(l, "poke %x %x", &p, &w) == 2) W32(g_mem, p, w);
        else if (sscanf(l, "dump %x %x %499s", &p, &w, s) == 3) { FILE *o = fopen(s, "wb"); if (o) { fwrite(g_mem + p, 1, w, o); fclose(o); } }
        else if (sscanf(l, "pad %499s %d", s, &x) == 2) { make_pad(); SDL_SetJoystickVirtualButton(test_pad, SDL_GetGamepadButtonFromString(s), x != 0); }
        else if (sscanf(l, "stick %1s %d %d", s, &x, &y) == 3) { make_pad(); int o = *s == 'r' ? SDL_GAMEPAD_AXIS_RIGHTX : SDL_GAMEPAD_AXIS_LEFTX; SDL_SetJoystickVirtualAxis(test_pad, o, (Sint16)(x*32767/100)); SDL_SetJoystickVirtualAxis(test_pad, o + 1, (Sint16)(y*32767/100)); }
        else if (sscanf(l, "trigger %1s %d", s, &x) == 2) { make_pad(); SDL_SetJoystickVirtualAxis(test_pad, *s == 'r' ? SDL_GAMEPAD_AXIS_RIGHT_TRIGGER : SDL_GAMEPAD_AXIS_LEFT_TRIGGER, (Sint16)(x*655 - 32768)); }
        else if (!strncmp(l, "items", 5)) g_items = atoi(l + 5) > 1 ? atoi(l + 5) : 1;
        else if (sscanf(l, "versus %499s", s) == 1) { extern int g_hold, g_slow; extern float g_testt; char q[520]; g_testt = .5f; for (int k = 0; k < 2; k++) { g_slow = k; snprintf(q, sizeof q, "%s-%d.png", s, k); save(q); g_hold = 1; } double sum[2] = {0}, w; for (int k = 0; k < 12; k++) { g_slow = k & 1; sum[k & 1] += gpu_bench(60, 3840, 2160, &w); } g_slow = g_hold = 0; g_testt = -1; fprintf(stderr, "versus: %.2f ms at 4K, %.2f without short cuts\n", sum[0]/6, sum[1]/6); }
        else if (sscanf(l, "slow %lf", &v) == 1) { extern int g_slow, g_hold; g_slow = v > 0; g_hold = v >= 0; }        /* 0, 1: the picture stays, with and without short cuts; -1: on */
        else if (sscanf(l, "bench %lf", &v) == 1) { double worst; refresh(); double a = gpu_bench(600, (int)(v*16/9), (int)v, &worst); fprintf(stderr, "bench %.0f lines: %.2f ms a picture, slowest %.2f\n", v, a, worst); void poses_report(void); poses_report(); }
        else if (sscanf(l, "burst %499s", s) == 1) { extern float g_testt; extern int g_hold; for (int k = 0; k < 5; k++) { char q[520]; snprintf(q, sizeof q, "%s-%d.png", s, k); g_testt = (float)k/4; save(q); g_hold = 1; } g_hold = 0; g_testt = -1; }
        else if (sscanf(l, "moment %lf", &v) == 1) { extern float g_testt; g_testt = (float)v; }
        else if (!strncmp(l, "say ", 4)) fprintf(stderr, "ctl: %s", l + 4);
        else if (sscanf(l, "heal %d", &x) == 1) { extern int g_heal; g_heal = x; }
        else if (!strncmp(l, "go ", 3)) { extern char g_go[200]; snprintf(g_go, sizeof g_go, "%s", l + 3); }
        else if (!strncmp(l, "quit", 4)) quit(0);
    }
    fclose(f);
}
void app_error(const char *msg) { fprintf(stderr, "%s\n", msg); if (!headless && !getenv("TOD_HEADLESS")) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Throne of Darkness", msg, 0); }
/* userdata/settings.txt: lines "name=number", written by the launcher */
static int o_full, o_height = 720, o_art = 1;
static void settings(void) {
    char p[1100], l[300], k[50]; int v; snprintf(p, sizeof p, "%s/settings.txt", g_user); FILE *f = fopen(p, "r"); if (!f) return;
    while (fgets(l, sizeof l, f)) if (!strncmp(l, "controller=", 11)) pad_choose(l + 11); else if (sscanf(l, "%49[a-z]=%d", k, &v) == 2) {
        if (!strcmp(k, "wide")) g_ext = v ? 160 : 0; else if (!strcmp(k, "fullscreen")) o_full = v; else if (!strcmp(k, "window") && v >= 480 && v <= 4320) o_height = v;
        else if (!strcmp(k, "smooth")) g_smooth = v; else if (!strcmp(k, "antialias")) g_aa = v; else if (!strcmp(k, "art")) o_art = v; }
    fclose(f);
}
void video_main(void) {
    headless = getenv("TOD_HEADLESS") != 0; fm = SDL_CreateMutex(); scene_init(); settings(); const char *g = getenv("RECOMPLAUNCHER_MODE"); if (g && !strcmp(g, "bigpicture")) o_full = 1; g = getenv("RC_GPU"); gpu = !g || atoi(g);
    if (headless) { SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy"); SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1"); if (!gpu) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy"); }
    if (!SDL_Init(SDL_INIT_VIDEO)) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); exit(1); }
    if (!headless) { if (!(win = SDL_CreateWindow("Throne of Darkness", g_ext ? o_height*16/9 : o_height*4/3, o_height, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (o_full ? SDL_WINDOW_FULLSCREEN : 0)))) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); exit(1); } SDL_HideCursor(); SDL_StartTextInput(win); }
    if (headless) SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"); pad_init(g_user);
    g = getenv("RC_ART"); if (g && *g && o_art) art_open(g);        /* before the graphics: it says how much room they need */
    if (gpu && !gpu_init(win)) { app_error("This computer's graphics could not be started."); exit(1); }
    if ((g = getenv("RC_EXT"))) g_ext = atoi(g)/32*32; if ((g = getenv("RC_SMOOTH"))) g_smooth = atoi(g);
    void quests_init(void), quests_frame(void); quests_init(); guest_main(); const char *q = getenv("RC_QUIT_MS"); u64 end = q ? SDL_GetTicks() + (u64)atoll(q) : ~0ull, last = 0;
    for (;;) {
        SDL_Event e; while (SDL_PollEvent(&e)) if (!headless || e.type == SDL_EVENT_QUIT || (e.type >= SDL_EVENT_GAMEPAD_AXIS_MOTION && e.type <= SDL_EVENT_GAMEPAD_REMOVED && test_pad)) event(&e);
        quests_frame(); if (!headless || test_pad) pad_tick(); control(); if (SDL_GetTicks() > end) { fprintf(stderr, "test run finished, %u pictures\n", frames); sps_report(); quit(0); }
        if (headless) { if (gpu && SDL_GetTicks() - last > (getenv("RC_TRACK") ? 15 : 200)) { last = SDL_GetTicks(); int w, h; test_size(&w, &h); refresh(); gpu_shot(0, 180*w/h, 180, 0, 0); } SDL_Delay(5); continue; }
        refresh(); gpu_present(fx, fy);
    }
}
