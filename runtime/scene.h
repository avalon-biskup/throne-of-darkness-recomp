/* What the game draws in one tick, kept as a list so it can be drawn again larger and between ticks. */
#pragma once
#include "runtime.h"
#include <SDL3/SDL.h>
#define PAGE 2048                       /* atlas layers are PAGE x PAGE; the last one is refilled for each scene */
#define LAYERS 16                       /* the last is the software picture, the POSES before it: poses between two drawings */
#define POSES 6
#define DYN (LAYERS - 1)
#define LW 1024                         /* brightness grids */
#define LH 256
#define BPAGE 4096                      /* layers with redrawn art, 4 atlas pixels per game pixel */
extern int g_blayers;                   /* 4 of them, or 2 without a pack of redrawn art: only the title's sides */
enum { P_OVER, P_SUB };          /* how a quad meets what is behind it */
enum { M_ART, M_SOLID, M_SHADOW };
typedef struct {                        /* as the shader reads it, in game pixels */
    float x, y, w, h;                   /* where */
    float sx, sy, sw, sh;               /* which part of the atlas layer */
    float r, g, b, a;                   /* added colour, opacity (solid: the colour itself) */
    float lx, ly, lw, lh;               /* brightness grid; lw 0: none, lx is the brightness */
    float ox, oy, cw, ch;               /* its origin relative to the quad and its cell size */
    float layer, mode, shear, scale;    /* shear: the top's sideways shift; scale: atlas pixels per game pixel */
} quad;
typedef struct { int z, order; u8 pipe, world, lit; u8 tip; float clip[4]; /* left, top, right, bottom; not for the world */ float dx, dy; /* previous place minus this one */ float moved; quad q; u8 panel; /* slides with its limits: 1 left, 2 right */ int pose; /* 0, or 1 + its place in the scene's poses */ } item;
typedef struct { quad q[4], now; u64 key; float tall, was; int shadow, seen; /* key: not 0, still to come; now: the figure as it is, its height, and where its lower edge was before, from the upper edge now */ } pose;      /* a figure as it was before, and a quarter, half and three quarters of the way to now */
typedef struct { int layer, x, y, w, h; u32 *px; int big; } upload;      /* RGBA, colour multiplied by opacity */
typedef struct {
    item *it; int n, cap; upload *up; int nup, capup; u8 light[LW*LH]; int lx, ly, lrow; int dx, dy, drow;
    float camdx, camdy; int world; u64 when; double tick; pose *ps; int nps, capps;
} scene;
typedef struct { int on; float hx, hy; quad q[4]; int n; } pointer;
extern int g_ext;                       /* how many more pixels of the world are drawn on each side */
/* pad.c, and what it needs from video.c. pad_view: 0 only a menu or a film, 1 the world with a panel or menu, 2 the world alone */
void pad_choose(const char *which); void pad_init(const char *user); void pad_event(const SDL_Event *e); void pad_tick(void); void pad_release(void);
int pad_view(void); void pad_place(float x, float y); void pad_move(float dx, float dy); void pad_button(int b, int down); void pad_key(SDL_Scancode sc, int down); void pad_char(int ch);
int menu_step(float *x, float *y, int d); void pad_at(float *x, float *y);
extern _Atomic int g_panels;            /* a panel is open over the world */
void scene_init(void);
void art_open(const char *path);         /* a pack of redrawn art made by tools/art.py */
void scene_lock(void); void scene_unlock(void);
extern float g_vis;                     /* how many of these fit the window's shape */
int scene_mouse(float x, float y);       /* the game's own x for a place on the wide screen: the bar below is drawn wider than the game knows */
scene *scene_take(void); void scene_poses(scene *s);                /* newest finished scene if there is a new one, else null; valid until the next take */
int scene_uploads(upload **u);          /* art new to the atlas; free each px and the array */
pointer *scene_pointer(void);
int scene_publish(void);                /* at a flip: is this picture a scene? */
