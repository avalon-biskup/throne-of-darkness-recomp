#pragma once
#include <stdint.h>
/* One playing sound: 16-bit PCM owned by the host.  For long sounds a thread fills pcm while it plays. */
typedef struct voice { int used, state, loops, ch, rate, is3d; int16_t *pcm; uint32_t cap; _Atomic uint32_t ready; _Atomic int done, stop;
    double pos; float vol, x, y, z, dmin, dmax, gl, gr; void *th; uint8_t *file; uint32_t size; } voice;
enum { V_FREE = 1, V_DONE = 2, V_PLAYING = 4, V_STOPPED = 8 };         /* Miles' numbers */
voice *voice_new(void); void voice_free(voice *v);
int voice_wav(voice *v, const uint8_t *p, uint32_t n);                  /* whole sound now */
int voice_file(voice *v, uint8_t *owned, uint32_t n);                   /* any container, decoded while playing */
void voice_play(voice *v, int from_start); void voice_pause(voice *v);
double voice_time(voice *v);
