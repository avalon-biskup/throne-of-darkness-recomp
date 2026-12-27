/* The Miles Sound System calls the game makes, on one SDL audio stream.  WAV samples (PCM and IMA ADPCM) are read here, music by FFmpeg. */
#include "runtime.h"
#include "sound.h"
#include <SDL3/SDL.h>
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswresample/swresample.h>
#define RATE 48000
static SDL_AudioStream *out; static SDL_Mutex *mu; static voice vs[256]; static FILE *rec; static u32 plays;
static void lk(void) { if (!mu) { SDL_Mutex *n = SDL_CreateMutex(); mu = n; } SDL_LockMutex(mu); }
static void ul(void) { SDL_UnlockMutex(mu); }

/* ---- mixing */
static void gains(voice *v) {
    float g = v->vol, l = 1, r = 1;
    if (v->is3d) { float d = sqrtf(v->x*v->x + v->y*v->y + v->z*v->z);
        if (d > v->dmin && v->dmin > 0) g *= v->dmin/d;
        if (d > 0) { float p = v->x/d; l = sqrtf((1 - p)/2)*1.2f; r = sqrtf((1 + p)/2)*1.2f; if (l > 1) l = 1; if (r > 1) r = 1; } }
    v->gl = g*l; v->gr = g*r;
}
static inline float at(voice *v, s64 i, s64 n, int c) {
    if (i < 0) i = 0; if (i >= n) { if (v->loops == 1 || !v->done) return 0; i %= n; }
    return v->pcm[i*v->ch + (v->ch > 1 ? c : 0)]/32768.f;
}
static void mix(float *a, int frames) {
    for (int k = 0; k < 256; k++) { voice *v = &vs[k]; if (!v->used || v->state != V_PLAYING || !v->pcm) continue;
        double st = (double)v->rate/RATE; gains(v);
        for (int i = 0; i < frames; i++) { s64 n = v->ready;
            if (v->pos >= (double)n) { if (!v->done) break; if (!n || v->loops == 1) { v->state = V_DONE; break; } if (v->loops > 1) v->loops--; v->pos -= (double)n; if (v->pos >= (double)n) v->pos = 0; }
            s64 p = (s64)v->pos; float t = (float)(v->pos - (double)p);
            for (int c = 0; c < 2; c++) { float s0 = at(v, p-1, n, c), s1 = at(v, p, n, c), s2 = at(v, p+1, n, c), s3 = at(v, p+2, n, c);        /* Hermite */
                float s = s1 + .5f*t*(s2 - s0 + t*(2*s0 - 5*s1 + 4*s2 - s3 + t*(3*(s1 - s2) + s3 - s0)));
                a[2*i + c] += s*(c ? v->gr : v->gl); }
            v->pos += st; }
    }
    for (int i = 0; i < 2*frames; i++) { float x = a[i]; a[i] = x > .8f ? .8f + .2f*tanhf((x - .8f)*5) : x < -.8f ? -.8f + .2f*tanhf((x + .8f)*5) : x; }
}
static void SDLCALL feed(void *u, SDL_AudioStream *s, int need, int total) {
    (void)u; (void)total; static float a[4096];
    while (need > 0) { int n = need/8; if (n > 2048) n = 2048; if (n < 1) n = 1; memset(a, 0, (size_t)n*8); lk(); mix(a, n); ul(); SDL_PutAudioStreamData(s, a, n*8);
        if (rec) { fwrite(a, 8, (size_t)n, rec); fflush(rec); } need -= n*8; }
}
static void sound_open(void) {
    if (out) return; lk(); ul(); if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) { fprintf(stderr, "sound: %s\n", SDL_GetError()); return; }
    if (getenv("RC_REC")) rec = fopen(getenv("RC_REC"), "wb");         /* tests: raw 32-bit float stereo at 48 kHz */
    SDL_AudioSpec sp = {SDL_AUDIO_F32, 2, RATE}; out = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &sp, feed, 0);
    if (!out) fprintf(stderr, "sound: %s\n", SDL_GetError()); else SDL_ResumeAudioStreamDevice(out);
}

/* ---- voices */
voice *voice_new(void) { sound_open(); lk(); voice *v = 0; for (int k = 0; k < 256 && !v; k++) if (!vs[k].used) v = &vs[k];
    if (v) { memset(v, 0, sizeof *v); v->used = 1; v->state = V_DONE; v->loops = 1; v->vol = 1; v->dmin = 1; v->dmax = 1e9f; } ul(); return v; }
static void drop(voice *v) {
    if (v->th) { v->stop = 1; SDL_WaitThread(v->th, 0); v->th = 0; v->stop = 0; }
    lk(); free(v->pcm); v->pcm = 0; free(v->file); v->file = 0; v->ready = 0; v->pos = 0; v->state = V_DONE; ul();
}
void voice_free(voice *v) { if (!v) return; drop(v); lk(); v->used = 0; ul(); }
void voice_play(voice *v, int again) { lk(); if (again) v->pos = 0; v->state = V_PLAYING; plays++; ul(); }
void voice_pause(voice *v) { lk(); if (v->state == V_PLAYING) v->state = V_STOPPED; ul(); }
double voice_time(voice *v) { return v->rate ? v->pos/v->rate : 0; }

typedef struct { u32 fmt, ch, rate, block, bits, samples; const u8 *data; u32 len; } wav;
static u32 r32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
static u32 r16(const u8 *p) { return (u32)(p[0] | p[1] << 8); }
static int wav_info(const u8 *p, u32 n, wav *w) {
    memset(w, 0, sizeof *w); if (memcmp(p, "RIFF", 4) || memcmp(p + 8, "WAVE", 4)) return 0; if (!n) n = r32(p + 4) + 8;
    for (u32 o = 12; o + 8 <= n;) { u32 s = r32(p + o + 4); const u8 *q = p + o + 8;
        if (!memcmp(p + o, "fmt ", 4)) { w->fmt = r16(q); w->ch = r16(q+2); w->rate = r32(q+4); w->block = r16(q+12); w->bits = r16(q+14); }
        if (!memcmp(p + o, "fact", 4)) w->samples = r32(q);
        if (!memcmp(p + o, "data", 4)) { w->data = q; w->len = s < n - o - 8 ? s : n - o - 8; break; }
        o += 8 + s + (s & 1); }
    return w->data && w->ch && w->rate;
}
static const s16 stepsz[89] = {7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
static u32 ima(const wav *w, s16 *o, u32 cap) {
    static const s8 ix[8] = {-1,-1,-1,-1,2,4,6,8}; u32 n = 0, ch = w->ch;
    for (u32 b = 0; b + 4*ch <= w->len && w->block; b += w->block) { const u8 *p = w->data + b; u32 len = w->len - b < w->block ? w->len - b : w->block; int pr[2] = {0}, id[2] = {0};
        for (u32 c = 0; c < ch; c++) { pr[c] = (s16)r16(p + 4*c); id[c] = p[4*c+2] > 88 ? 88 : p[4*c+2]; if (n < cap) o[n*ch + c] = (s16)pr[c]; } n++;
        for (u32 q = 4*ch; q + 4*ch <= len; q += 4*ch, n += 8) for (u32 c = 0; c < ch; c++) for (u32 k = 0; k < 8; k++) { int x = p[q + 4*c + k/2] >> (k & 1 ? 4 : 0) & 15, s = stepsz[id[c]], d = s >> 3;
            if (x & 4) d += s; if (x & 2) d += s >> 1; if (x & 1) d += s >> 2; pr[c] += x & 8 ? -d : d; pr[c] = pr[c] > 32767 ? 32767 : pr[c] < -32768 ? -32768 : pr[c];
            id[c] += ix[x & 7]; id[c] = id[c] < 0 ? 0 : id[c] > 88 ? 88 : id[c]; if (n + k < cap) o[(n + k)*ch + c] = (s16)pr[c]; } }
    return n < cap ? n : cap;
}
int voice_wav(voice *v, const u8 *p, u32 n) {
    wav w; if (!wav_info(p, n, &w) || w.ch > 2) return 0; drop(v); u32 fr;
    if (w.fmt == 1) { fr = w.len/(w.ch*w.bits/8); s16 *o = malloc((size_t)fr*w.ch*2 + 4); if (w.bits == 8) for (u32 k = 0; k < fr*w.ch; k++) o[k] = (s16)((w.data[k] - 128)*256); else memcpy(o, w.data, (size_t)fr*w.ch*2); v->pcm = o; }
    else if (w.fmt == 0x11) { u32 cap = (w.len/(w.block ? w.block : 1) + 1)*(w.block*2); v->pcm = malloc((size_t)cap*w.ch*2 + 4); fr = ima(&w, v->pcm, cap); if (w.samples && w.samples < fr) fr = w.samples; }
    else { u8 *f = malloc(n); memcpy(f, p, n); return voice_file(v, f, n); }
    v->ch = (int)w.ch; v->rate = (int)w.rate; v->ready = fr; v->cap = fr; v->done = 1; return 1;
}
typedef struct { const u8 *p; s64 n, at; } mem;
static int m_read(void *u, u8 *b, int n) { mem *m = u; if (m->at >= m->n) return AVERROR_EOF; if (n > m->n - m->at) n = (int)(m->n - m->at); memcpy(b, m->p + m->at, (size_t)n); m->at += n; return n; }
static s64 m_seek(void *u, s64 o, int w) { mem *m = u; if (w & AVSEEK_SIZE) return m->n; w &= 3; m->at = w == 1 ? m->at + o : w == 2 ? m->n + o : o; return m->at; }
void *av_mem_open(const u8 *p, u32 n) {
    AVFormatContext *fc = avformat_alloc_context(); mem *m = calloc(1, sizeof *m); m->p = p; m->n = n;
    fc->pb = avio_alloc_context(av_malloc(32768), 32768, 0, m, m_read, 0, m_seek); if (avformat_open_input(&fc, 0, 0, 0) < 0) return 0; avformat_find_stream_info(fc, 0); return fc;
}
void av_mem_close(void *f) { AVFormatContext *fc = f; if (!fc) return; AVIOContext *io = fc->pb; void *o = io->opaque; avformat_close_input(&fc); av_freep(&io->buffer); avio_context_free(&io); free(o); }
static int SDLCALL decode(void *u) {
    voice *v = u; AVFormatContext *fc = av_mem_open(v->file, v->size); const AVCodec *cd = 0; if (!fc) { v->done = 1; return 0; }
    int s = av_find_best_stream(fc, AVMEDIA_TYPE_AUDIO, -1, -1, &cd, 0); AVCodecContext *c = s >= 0 ? avcodec_alloc_context3(cd) : 0; SwrContext *sw = 0; AVPacket *p = av_packet_alloc(); AVFrame *f = av_frame_alloc();
    if (c && avcodec_parameters_to_context(c, fc->streams[s]->codecpar) >= 0 && avcodec_open2(c, cd, 0) >= 0) { int eof = 0; AVChannelLayout st = AV_CHANNEL_LAYOUT_STEREO;
        while (!eof && !v->stop) {
            if (av_read_frame(fc, p) < 0) { avcodec_send_packet(c, 0); eof = 1; } else { if (p->stream_index == s) avcodec_send_packet(c, p); av_packet_unref(p); }
            while (avcodec_receive_frame(c, f) >= 0) {
                if (!sw) { if (f->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC) av_channel_layout_default(&f->ch_layout, f->ch_layout.nb_channels); swr_alloc_set_opts2(&sw, &st, AV_SAMPLE_FMT_S16, RATE, &f->ch_layout, f->format, f->sample_rate, 0, 0); if (swr_init(sw) < 0) { eof = 1; break; } }
                int n = swr_get_out_samples(sw, f->nb_samples); u32 at = v->ready; if (n <= 0) continue;
                if (at + (u32)n > v->cap) { u32 nc = v->cap*2 + (u32)n + RATE*10; s16 *b = malloc((size_t)nc*4); if (at) memcpy(b, v->pcm, (size_t)at*4); lk(); s16 *o = v->pcm; v->pcm = b; v->cap = nc; ul(); free(o); }
                u8 *o = (u8 *)(v->pcm + at*2); n = swr_convert(sw, &o, n, (const u8 **)f->data, f->nb_samples); if (n > 0) v->ready = at + (u32)n; }
        } }
    swr_free(&sw); av_packet_free(&p); av_frame_free(&f); avcodec_free_context(&c); av_mem_close(fc); v->done = 1; return 0;
}
int voice_file(voice *v, u8 *owned, u32 n) { drop(v); v->file = owned; v->size = n; v->done = 0; v->ready = 0; v->cap = 0; v->ch = 2; v->rate = RATE; v->th = SDL_CreateThread(decode, "music", v); return v->th != 0; }

/* ---- the Miles calls; a handle is a guest block whose first word is 1 + the voice number */
static u32 handle(voice *v) { if (!v) return 0; u32 h = heap_alloc(64, 1); W32(g_mem, h, (u32)(v - vs) + 1); return h; }
static voice *V(u32 h) { static voice none; if (!h) return &none; u32 k = L32(g_mem, h); return k && k <= 256 ? &vs[k-1] : &none; }
static float F(u32 v) { float f; memcpy(&f, &v, 4); return f; }
API(open_digital) { U sound_open(); return heap_alloc(256, 1); }
API(new_sample) { U return handle(voice_new()); }
API(new_3d) { U voice *v = voice_new(); if (v) v->is3d = 1; return handle(v); }
API(free_sample) { U voice *v = V(a[0]); if (v->used) { voice_free(v); W32(m, a[0], 0); heap_free(a[0]); } return 0; }
API(init) { U voice *v = V(a[0]); if (v->used) { drop(v); v->loops = 1; v->vol = 1; } return 1; }
API(named_file) { U int r = a[2] && V(a[0])->used && voice_wav(V(a[0]), m + a[2], a[3]); if (!r) fprintf(stderr, "sound: cannot read a %s sample\n", STR(a[1])); return (u32)r; }
API(file_3d) { U wav w; return a[1] && V(a[0])->used && wav_info(m + a[1], 0, &w) && voice_wav(V(a[0]), m + a[1], (u32)(w.data - (m + a[1])) + w.len); }
API(wav_info) { U wav w; if (!a[0] || !wav_info(m + a[0], 0, &w)) return 0; u32 p = a[1]; u32 s = w.fmt == 1 ? w.len/(w.ch*w.bits/8) : w.samples;
    u32 x[9] = {w.fmt, (u32)(w.data - m), w.len, w.rate, w.bits, w.ch, s, w.block, (u32)(w.data - m)}; memcpy(m + p, x, 36); return 1; }
API(start) { U voice *v = V(a[0]); if (v->used) voice_play(v, 1); return 0; }
API(resume) { U voice *v = V(a[0]); if (v->used && v->state == V_STOPPED) voice_play(v, 0); return 0; }
API(stop) { U voice_pause(V(a[0])); return 0; }
API(end) { U lk(); V(a[0])->state = V_DONE; ul(); return 0; }
API(pause_stream) { U voice *v = V(a[0]); if (a[1]) voice_pause(v); else if (v->used && v->state == V_STOPPED) voice_play(v, 0); return 0; }
API(status) { U voice *v = V(a[0]); return v->used ? (u32)v->state : V_DONE; }
API(volume) { U V(a[0])->vol = (float)(s32)a[1]/127.f; return 0; }
API(loops) { U V(a[0])->loops = (int)a[1]; return 0; }
API(position) { U voice *v = V(a[0]); v->x = F(a[1]); v->y = F(a[2]); v->z = F(a[3]); return 0; }
API(distances) { U voice *v = V(a[0]); v->dmax = F(a[1]); v->dmin = F(a[2]); return 0; }
API(open_stream) { U char *n = STR(a[1]); if (g_verbose) fprintf(stderr, "stream %s\n", n);
    /* inside an archive: four backslashes, handle of the open file, size; it starts where the file stands */
    u32 fh = 0, size = 0; FILE *f = 0; const char *q = n; while (*q == '\\') q++;
    int own = 0; if (q - n >= 2 && sscanf(q, "%u,%u", &fh, &size) == 2) f = handle_file(fh); else { f = open_guest(n, 0); own = 1; }
    if (!f) { fprintf(stderr, "sound: no stream %s\n", n); return 0; }
    if (!size) { fseek(f, 0, SEEK_END); size = (u32)ftell(f); rewind(f); } long keep = ftell(f); u8 *b = malloc(size); size = (u32)fread(b, 1, size, f); if (own) fclose(f); else fseek(f, keep, SEEK_SET);
    voice *v = voice_new(); if (!v) { free(b); return 0; } voice_file(v, b, size); return handle(v); }
API(enum_3d) { U static u32 name; if (!name) { name = heap_alloc(64, 1); strcpy(STR(name), "Miles Fast 2D Positional Audio"); } if (L32(m, a[0])) return 0; W32(m, a[0], 1); W32(m, a[1], 1); W32(m, a[2], name); return 1; }
API(attr_3d) { U if (g_verbose) fprintf(stderr, "3D attribute %s\n", STR(a[1])); W32(m, a[2], strstr(STR(a[1]), "samples") ? 64 : 0); return 0; }
API(no_error) { U static u32 s; if (!s) s = heap_alloc(16, 1); return s; }
API(listener) { U return heap_alloc(64, 1); }
#define A(n,k,f) {"_AIL_" n, k, f},
const api mss_apis[] = {
    A("startup@0",0,api_one) A("shutdown@0",0,api_ok) A("set_redist_directory@4",1,api_no_error) A("last_error@0",0,api_no_error) A("open_digital_driver@16",4,api_open_digital) A("waveOutClose@4",1,api_ok)
    A("allocate_sample_handle@4",1,api_new_sample) A("release_sample_handle@4",1,api_free_sample) A("init_sample@4",1,api_init) A("set_named_sample_file@20",5,api_named_file) A("WAV_info@8",2,api_wav_info)
    A("start_sample@4",1,api_start) A("stop_sample@4",1,api_stop) A("resume_sample@4",1,api_resume) A("end_sample@4",1,api_end) A("sample_status@4",1,api_status) A("set_sample_volume@8",2,api_volume) A("set_sample_loop_count@8",2,api_loops)
    A("open_stream@12",3,api_open_stream) A("close_stream@4",1,api_free_sample) A("start_stream@4",1,api_start) A("pause_stream@8",2,api_pause_stream) A("stream_status@4",1,api_status) A("set_stream_volume@8",2,api_volume) A("set_stream_loop_count@8",2,api_loops)
    A("enumerate_3D_providers@12",3,api_enum_3d) A("open_3D_provider@4",1,api_ok) A("close_3D_provider@4",1,api_ok) A("3D_provider_attribute@12",3,api_attr_3d) A("set_3D_speaker_type@8",2,api_ok) A("set_3D_room_type@8",2,api_ok)
    A("open_3D_listener@4",1,api_listener) A("close_3D_listener@4",1,api_ok) A("allocate_3D_sample_handle@4",1,api_new_3d) A("release_3D_sample_handle@4",1,api_free_sample) A("set_3D_sample_file@8",2,api_file_3d)
    A("start_3D_sample@4",1,api_start) A("stop_3D_sample@4",1,api_stop) A("resume_3D_sample@4",1,api_resume) A("end_3D_sample@4",1,api_end) A("3D_sample_status@4",1,api_status) A("set_3D_sample_volume@8",2,api_volume)
    A("set_3D_sample_loop_count@8",2,api_loops) A("set_3D_sample_distances@12",3,api_distances) A("set_3D_position@16",4,api_position) A("set_3D_velocity_vector@16",4,api_ok) A("set_3D_sample_effects_level@8",2,api_ok) {0} };
