/* Controllers. The game only knows a mouse and a keyboard: the left stick walks (it holds the left button beside the commander), the right one
   moves the pointer, the buttons click and press keys. userdata/controller.txt says which does what. */
#include "runtime.h"
#include "scene.h"
#include "buttons.h"
#include <math.h>
enum { NONE, CLICK, RIGHT, KEY };
typedef struct { const char *name, *note, *first; int gb; /* SDL's button, or -1 - its axis for a trigger */ int what; SDL_Scancode sc; int on; } bind;
#define BIND(name, first, sdl, note, xbox, playstation, nintendo) {name, note, first, sdl},
static bind B[] = {PAD_BUTTONS(BIND)};
enum { NB = sizeof B/sizeof *B };
/* settings.txt's controller=: "auto" (the one pressed last), "1" to "4" (in the order they are connected), or, as the launchers write it, "ID#N NAME": the
   Nth of that kind (pad_list prints these). While the chosen one is not there, any other works. */
static char want[200];
void pad_choose(const char *w) { snprintf(want, sizeof want, "%s", w); want[strcspn(want, "\r\n")] = 0; if (!strcmp(want, "auto")) want[0] = 0; }
static void ident(SDL_JoystickID *id, int n, int k, char *out, size_t cap) { char g[40], h[40]; int nth = 1; SDL_GUIDToString(SDL_GetGamepadGUIDForID(id[k]), g, sizeof g); for (int j = 0; j < k && j < n; j++) { SDL_GUIDToString(SDL_GetGamepadGUIDForID(id[j]), h, sizeof h); nth += !strcmp(g, h); } snprintf(out, cap, "%s#%d", g, nth); }
static SDL_JoystickID chosen(void) {      /* 0: none was chosen, or it is not connected */
    if (!want[0]) return 0; int n = 0; SDL_JoystickID *id = SDL_GetGamepads(&n), r = 0; int num = strlen(want) == 1 ? atoi(want) : 0; char s[60]; size_t len = strcspn(want, " ");
    if (num) r = num <= n ? id[num - 1] : 0; else { for (int k = 0; k < n && !r; k++) { ident(id, n, k, s, sizeof s); if (strlen(s) == len && !strncmp(s, want, len)) r = id[k]; }
        for (int k = 0; k < n && !r && want[len]; k++) { const char *nm = SDL_GetGamepadNameForID(id[k]); if (nm && !strcmp(nm, want + len + 1)) r = id[k]; } }
    SDL_free(id); return r;
}
/* throne --pads: the controllers connected, each time that changes: lines "ID#N NAME", each with a line "+0" (Xbox names on the
   buttons), "+1" (PlayStation) or "+2" (Nintendo), then ".". Also writes the first controller.txt, for the launcher to change. */
static void write_first(const char *path);
static int kind(SDL_GamepadType t) { return t >= SDL_GAMEPAD_TYPE_PS3 && t <= SDL_GAMEPAD_TYPE_PS5 ? 1 : t >= SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO && t <= SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR ? 2 : 0; }
int pad_list(void) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD) && !SDL_Init(SDL_INIT_GAMEPAD)) return 1; char last[2000] = "-", now[2000], s[60];
    const char *user = getenv("TOD_USER"); if (user && *user) { char p[1100]; SDL_CreateDirectory(user); snprintf(p, sizeof p, "%s/controller.txt", user); if (!SDL_GetPathInfo(p, 0)) write_first(p); }
    for (;;) { SDL_Event e; while (SDL_PollEvent(&e)) if (e.type == SDL_EVENT_QUIT) return 0; int n = 0; SDL_JoystickID *id = SDL_GetGamepads(&n); now[0] = 0;
        for (int k = 0; k < n && k < 12; k++) { ident(id, n, k, s, sizeof s); const char *nm = SDL_GetGamepadNameForID(id[k]); snprintf(now + strlen(now), sizeof now - strlen(now), "%s %.90s\n+%d\n", s, nm ? nm : "Controller", kind(SDL_GetGamepadTypeForID(id[k]))); } SDL_free(id);
        if (strcmp(now, last)) { strcpy(last, now); if (printf("%s.\n", now) < 0 || fflush(stdout)) return 0; } SDL_Delay(400); }
}
static float speed = 100, dead = 20; static SDL_Gamepad *pad; static int walking, held; static char letter;
static int parse(bind *b, const char *v) {
    if (!SDL_strcasecmp(v, "none")) b->what = NONE; else if (!SDL_strcasecmp(v, "click")) b->what = CLICK; else if (!SDL_strcasecmp(v, "right click")) b->what = RIGHT;
    else { SDL_Scancode sc = !SDL_strcasecmp(v, "Shift") ? SDL_SCANCODE_LSHIFT : !SDL_strcasecmp(v, "Alt") ? SDL_SCANCODE_LALT : !SDL_strcasecmp(v, "Ctrl") ? SDL_SCANCODE_LCTRL : SDL_GetScancodeFromName(v);      /* SDL calls Alt "Option" on a Mac */
        if (!sc) return 0; b->what = KEY; b->sc = sc; } return 1;
}
static void write_first(const char *path) {
    FILE *f = fopen(path, "w"); if (!f) return;
    fprintf(f, "# Throne of Darkness: controller. The launcher's \"Buttons...\" changes this file; or change what a button does after its \"=\", while the game is closed.\n# Delete this file to get the first settings back.\n#\n"
        "# A button can do: click, right click, none, or press a key of the keyboard by its name:\n# A to Z, 0 to 9, F1 to F12, Space, Return, Escape, Tab, Shift, Alt, Ctrl...\n"
        "# Some of the game's keys: 1 to 4 potions, I inventory, C character, S spells, Q quests, M map, D warlord, B blacksmith, P priest, T tactics,\n"
        "# F formation, R retreat, X switch weapons, Space next samurai, F1 to F4 one samurai, 7 quick save, 0 quick load.\n#\n"
        "# The left stick walks, and moves the pointer while a panel or a menu is open. The right stick always moves the pointer.\n"
        "# In a menu, up and down go from button to button.\n# Where a name is asked for: up and down choose a letter, right adds one, left takes one away.\n");
    for (bind *b = B; b < B + NB; b++) { if (b->note) fprintf(f, "\n# %s\n", b->note); fprintf(f, "%s=%s\n", b->name, b->first); }
    fprintf(f, "\n# The pointer's speed, in percent\nspeed=100\n\n# How far a stick must move before it counts, in percent\ndeadzone=20\n"); fclose(f);
}
void pad_init(const char *user) {
    for (bind *b = B; b < B + NB; b++) parse(b, b->first);
    char p[1100], l[200], k[50], v[60]; snprintf(p, sizeof p, "%s/controller.txt", user); FILE *f = fopen(p, "r");
    if (!f) write_first(p); else { while (fgets(l, sizeof l, f)) if (sscanf(l, " %49[a-z0-9] = %59[^\r\n#]", k, v) == 2) { size_t n = strlen(v); while (n && v[n-1] == ' ') v[--n] = 0; int known = 0;
            if (!strcmp(k, "speed")) known = 1, speed = SDL_clamp((float)atof(v), 10, 500); else if (!strcmp(k, "deadzone")) known = 1, dead = SDL_clamp((float)atof(v), 1, 90);
            for (bind *b = B; b < B + NB; b++) if (!strcmp(k, b->name)) known = parse(b, v);
            if (!known) fprintf(stderr, "controller.txt: \"%s=%s\" is not understood\n", k, v); }
        fclose(f); }
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) fprintf(stderr, "controllers: %s\n", SDL_GetError());
}
static void act(bind *b, int down) {
    if (b->on == down) return; b->on = down;
    if (b->what == CLICK || b->what == RIGHT) { int n = b->what == CLICK ? 1 : 3; if (walking && n == 1) { pad_button(1, 0); walking = 0; } held += down ? 1 : -1; pad_button(n, down); }
    else if (b->what == KEY) pad_key(b->sc, down);
}
void pad_release(void) { for (bind *b = B; b < B + NB; b++) act(b, 0); if (walking) { pad_button(1, 0); walking = 0; } held = 0; }
/* A name (the clan's) is typed with the directions, one letter at a time. */
static int spell(int gb) {
    if (gb == SDL_GAMEPAD_BUTTON_DPAD_LEFT) { pad_char(8); letter = 0; return 1; }
    if (gb == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) { letter = 'a'; pad_char(letter); return 1; }
    int d = gb == SDL_GAMEPAD_BUTTON_DPAD_DOWN ? 1 : gb == SDL_GAMEPAD_BUTTON_DPAD_UP ? -1 : 0; if (!d) return 0;
    if (letter) { pad_char(8); letter = (char)('a' + (letter - 'a' + d + 26) % 26); } else letter = d > 0 ? 'a' : 'z';
    pad_char(letter); return 1;
}
static void use(SDL_JoystickID id) { SDL_Gamepad *g = SDL_GetGamepadFromID(id); if (!g || g == pad) return; if (pad) pad_release(); pad = g; fprintf(stderr, "controller: %s\n", SDL_GetGamepadName(pad)); }
void pad_event(const SDL_Event *e) {
    if (e->type == SDL_EVENT_GAMEPAD_ADDED) { if (!SDL_OpenGamepad(e->gdevice.which)) fprintf(stderr, "controller: %s\n", SDL_GetError()); SDL_JoystickID c = chosen(); if (c) use(c); else if (!pad) use(e->gdevice.which); }      /* all are opened: only then their buttons are heard */
    else if (e->type == SDL_EVENT_GAMEPAD_REMOVED) { SDL_Gamepad *g = SDL_GetGamepadFromID(e->gdevice.which); if (g && g == pad) { pad_release(); pad = 0; } if (g) SDL_CloseGamepad(g);
        if (!pad) { SDL_JoystickID c = chosen(); int n = 0; SDL_JoystickID *id = SDL_GetGamepads(&n); if (c) use(c); else if (n) use(id[0]); SDL_free(id); } }
    else if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e->type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
        if (!pad || SDL_GetGamepadID(pad) != e->gbutton.which) { if (!e->gbutton.down || chosen()) return; use(e->gbutton.which); }     /* none chosen: the one pressed last */
        int d = e->gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN ? 1 : e->gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP ? -1 : 0;
        if (d && e->gbutton.down && pad_view() != 2) { float x, y; pad_at(&x, &y); if (menu_step(&x, &y, d)) { pad_place(x, y); return; } }
        if (e->gbutton.down && pad_view() == 0 && spell(e->gbutton.button)) return;
        for (bind *b = B; b < B + NB; b++) if (b->gb == e->gbutton.button) act(b, e->gbutton.down); }
}
static float stick(int ax, int ay, float *x, float *y) {
    float X = (float)SDL_GetGamepadAxis(pad, ax)/32767, Y = (float)SDL_GetGamepadAxis(pad, ay)/32767, r = sqrtf(X*X + Y*Y), d = dead/100; if (r <= d) { *x = *y = 0; return 0; }
    float n = SDL_min(1, (r - d)/(1 - d)); *x = X/r; *y = Y/r; return n;
}
void pad_tick(void) {
    static u64 last; u64 t = SDL_GetTicksNS(); float dt = SDL_min(.1f, (float)(t - last)/1e9f); last = t; if (!pad) return;
    for (bind *b = B; b < B + NB; b++) if (b->gb < 0) { int v = SDL_GetGamepadAxis(pad, -1 - b->gb); act(b, b->on ? v > 9000 : v > 13000); }
    float lx, ly, rx, ry, l = stick(SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, &lx, &ly), r = stick(SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY, &rx, &ry); int walk = pad_view() == 2;
    if (walking && (!walk || l == 0)) { pad_button(1, 0); walking = 0; }
    if (walk && l > 0 && !held) { pad_place(400 + lx*130, 250 + ly*100); if (!walking) { pad_button(1, 1); walking = 1; } r = 0; }
    float s = 620*speed/100*dt; if (r > 0) pad_move(rx*r*r*s, ry*r*r*s); else if (!walk && l > 0) pad_move(lx*l*l*s, ly*l*l*s);
}
