#pragma once
#include <SDL3/SDL.h>
const char *gpu_compute(SDL_GPUDevice **d, SDL_GPUComputePipeline *p[4]);
extern int g_aa;                                    /* 0: no smoothing of outlines; set before gpu_init */
extern int g_smooth;                                /* 0: the plain pixels and places of each tick, for comparisons */
int gpu_init(SDL_Window *w);                        /* w null: only pictures for tests */
void gpu_soft(const u16 *p, int w, int h);          /* show this RGB565 picture (movies) until the next scene */
void gpu_view(int w, int h, float *s, float *x, float *y);
void gpu_present(float mx, float my);
int gpu_shot(const char *path, int w, int h, float mx, float my);
double gpu_bench(int n, int w, int h, double *worst);
