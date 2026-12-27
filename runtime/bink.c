/* Bink movies through FFmpeg. */
#include "runtime.h"
#include "sound.h"
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
void *av_mem_open(const u8 *p, u32 n); void av_mem_close(void *f);
typedef struct { u32 obj; u8 *file; AVFormatContext *fc; AVCodecContext *vc; int vs, have; AVFrame *fr; AVPacket *pk; struct SwsContext *sws; voice *snd; u64 start; double spf; int next; } movie;
static movie mv[4];
static movie *M(u32 o) { for (int k = 0; k < 4; k++) if (o && mv[k].obj == o) return &mv[k]; return 0; }
API(BinkOpen) { U movie *v = 0; for (int k = 0; k < 4 && !v; k++) if (!mv[k].obj) v = &mv[k]; if (!v) return 0; memset(v, 0, sizeof *v);
    int own = !(a[1] & 0x800000); FILE *f = own ? open_guest(STR(a[0]), 0) : handle_file(a[0]); if (!f) { fprintf(stderr, "movie: no file\n"); return 0; }
    long at = ftell(f); u32 h[2] = {0}; fread(h, 4, 2, f); if ((h[0] & 0xffffff) != 0x4b4942) { fprintf(stderr, "movie: not Bink (%x)\n", h[0]); if (own) fclose(f); return 0; }
    u32 n = h[1] + 8; v->file = malloc(n); fseek(f, at, SEEK_SET); n = (u32)fread(v->file, 1, n, f); if (own) fclose(f); else fseek(f, at, SEEK_SET);
    const AVCodec *cd = 0; v->fc = av_mem_open(v->file, n); if (!v->fc || (v->vs = av_find_best_stream(v->fc, AVMEDIA_TYPE_VIDEO, -1, -1, &cd, 0)) < 0) { fprintf(stderr, "movie: cannot read\n"); av_mem_close(v->fc); free(v->file); return 0; }
    v->vc = avcodec_alloc_context3(cd); avcodec_parameters_to_context(v->vc, v->fc->streams[v->vs]->codecpar); avcodec_open2(v->vc, cd, 0); v->fr = av_frame_alloc(); v->pk = av_packet_alloc();
    u32 o = v->obj = heap_alloc(1024, 1); const u8 *p = v->file; u32 num, den, fr; memcpy(&fr, p + 8, 4); memcpy(&num, p + 28, 4); memcpy(&den, p + 32, 4); v->spf = num ? (double)den/num : .0667;
    W32(m, o, (u32)v->vc->width); W32(m, o+4, (u32)v->vc->height); W32(m, o+8, fr); W32(m, o+12, 1); W32(m, o+0x14, num); W32(m, o+0x18, den); W32(m, o+0x20, a[1]); W32(m, o+0x28, n);
    if (g_verbose) fprintf(stderr, "movie %dx%d, %u frames, %.2f per second\n", v->vc->width, v->vc->height, fr, 1/v->spf);
    if (av_find_best_stream(v->fc, AVMEDIA_TYPE_AUDIO, -1, -1, 0, 0) >= 0 && (v->snd = voice_new())) { u8 *b = malloc(n); memcpy(b, v->file, n); voice_file(v->snd, b, n); }
    return o; }
API(BinkClose) { U movie *v = M(a[0]); if (!v) return 0; voice_free(v->snd); av_frame_free(&v->fr); av_packet_free(&v->pk); avcodec_free_context(&v->vc); av_mem_close(v->fc); sws_freeContext(v->sws); free(v->file); heap_free(v->obj); memset(v, 0, sizeof *v); return 0; }
API(BinkDoFrame) { U movie *v = M(a[0]); if (!v) return 0;
    if (!v->start) { v->start = now_us(); if (v->snd) voice_play(v->snd, 1); }
    for (;;) { int r = avcodec_receive_frame(v->vc, v->fr); if (r >= 0) { v->have = 1; break; } if (r != AVERROR(EAGAIN)) break;
        if (av_read_frame(v->fc, v->pk) < 0) avcodec_send_packet(v->vc, 0); else { if (v->pk->stream_index == v->vs) avcodec_send_packet(v->vc, v->pk); av_packet_unref(v->pk); } }
    return 0; }
API(BinkNextFrame) { U movie *v = M(a[0]); if (!v) return 0; u32 f = L32(m, a[0]+12), n = L32(m, a[0]+8); W32(m, a[0]+16, f); v->next++;
    if (f >= n) { f = 0; av_seek_frame(v->fc, v->vs, 0, AVSEEK_FLAG_BACKWARD); avcodec_flush_buffers(v->vc); if (v->snd) { v->start += (u64)(n*v->spf*1e6); v->next = 0; voice_play(v->snd, 1); } }
    W32(m, a[0]+12, f + 1); return 0; }
API(BinkWait) { U movie *v = M(a[0]); if (!v || !v->start) return 0; return now_us() < v->start + (u64)(v->next*v->spf*1e6); }
API(BinkCopyToBuffer) { U movie *v = M(a[0]); if (!v || !v->have) return 0; u32 t = a[6] & 15; enum AVPixelFormat f = t == 10 ? AV_PIX_FMT_RGB565LE : t == 9 || t == 8 ? AV_PIX_FMT_RGB555LE : AV_PIX_FMT_BGRA; if (t != 10 && g_verbose) fprintf(stderr, "movie: surface type %u\n", t);
    int w = v->vc->width, h = v->vc->height, B = f == AV_PIX_FMT_BGRA ? 4 : 2; v->sws = sws_getCachedContext(v->sws, w, h, v->fr->format, w, h, f, SWS_BICUBIC | SWS_ACCURATE_RND, 0, 0, 0);
    if ((s32)a[3] - (s32)a[5] < h) h = (s32)a[3] - (s32)a[5]; u8 *d[4] = {m + a[1] + a[5]*a[2] + a[4]*(u32)B}; int ls[4] = {(int)a[2]}; if (h > 0) sws_scale(v->sws, (const u8 *const *)v->fr->data, v->fr->linesize, 0, v->vc->height < h ? v->vc->height : h, d, ls); return 0; }
API(BinkGetRects) { U u32 o = a[0] + 0x34; W32(m, o, 0); W32(m, o+4, 0); W32(m, o+8, L32(m, a[0])); W32(m, o+12, L32(m, a[0]+4)); W32(m, a[0]+0xb4, 1); return 1; }
API(surface) { U return 10; }
/* A Bink buffer is only used in window mode, which this program does itself: decline, so the game uses its own surfaces. */
const api bink_apis[] = { {"_BinkOpen@8",2,api_BinkOpen},{"_BinkClose@4",1,api_BinkClose},{"_BinkDoFrame@4",1,api_BinkDoFrame},{"_BinkNextFrame@4",1,api_BinkNextFrame},{"_BinkWait@4",1,api_BinkWait},{"_BinkCopyToBuffer@28",7,api_BinkCopyToBuffer},
    {"_BinkGetRects@8",2,api_BinkGetRects},{"_BinkDDSurfaceType@4",1,api_surface},{"_BinkSetSoundSystem@8",2,api_one},{"_BinkOpenMiles@4",1,api_one},{"_BinkGetError@0",0,api_ok},{"_BinkBufferOpen@16",4,api_ok},{"_BinkBufferClose@4",1,api_ok},
    {"_BinkBufferLock@4",1,api_ok},{"_BinkBufferUnlock@4",1,api_ok},{"_BinkBufferBlit@12",3,api_ok},{"_BinkBufferSetOffset@12",3,api_ok},{0} };
