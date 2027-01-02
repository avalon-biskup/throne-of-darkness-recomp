/* Draws scenes with the graphics card: any size, smooth outlines, places between two ticks. */
#include "scene.h"
#include "gpu.h"
#include "shaders.h"
#ifdef _WIN32
/* Direct3D 12, for computers without Vulkan: Windows' own compiler turns the shaders into its format. */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3dcompiler.h>
static void *dxbc(const unsigned char *src, size_t n, const char *target, size_t *len) {
    HMODULE l = LoadLibraryA("d3dcompiler_47.dll"); pD3DCompile f = l ? (pD3DCompile)(void *)GetProcAddress(l, "D3DCompile") : 0; ID3DBlob *b = 0, *e = 0; if (!f) { fprintf(stderr, "graphics: no d3dcompiler_47.dll\n"); return 0; }
    HRESULT r = f(src, n, 0, 0, 0, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b, &e); if (e) { fprintf(stderr, "graphics: %s\n", (char *)ID3D10Blob_GetBufferPointer(e)); } if (FAILED(r)) return 0;
    *len = ID3D10Blob_GetBufferSize(b); return ID3D10Blob_GetBufferPointer(b);
}
#define FORMATS (SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXBC)
#else
#define FORMATS (SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_SPIRV)
#endif
static SDL_GPUDevice *dev; static SDL_Window *window; static SDL_GPUGraphicsPipeline *pipe_[2]; static SDL_GPUTexture *atlas, *big, *lights, *ms, *flat; static int tw, th; static SDL_GPUSampler *smp;
static SDL_GPUBuffer *vb; static SDL_GPUTransferBuffer *vt; static int vcap; static SDL_GPUTextureFormat fmt; static SDL_GPUSampleCount aa = SDL_GPU_SAMPLECOUNT_4;
int g_smooth = 1, g_aa = 1;
static int bad(const char *w) { fprintf(stderr, "graphics: %s: %s\n", w, SDL_GetError()); return 0; }
static SDL_GPUShader *shader(int frag) {
    int msl = (SDL_GetGPUShaderFormats(dev) & SDL_GPU_SHADERFORMAT_MSL) != 0;
    SDL_GPUShaderCreateInfo i = {.entrypoint = msl ? "main0" : "main", .format = msl ? SDL_GPU_SHADERFORMAT_MSL : SDL_GPU_SHADERFORMAT_SPIRV, .stage = frag ? SDL_GPU_SHADERSTAGE_FRAGMENT : SDL_GPU_SHADERSTAGE_VERTEX, .num_samplers = frag ? 3 : 0, .num_uniform_buffers = 1};
    if (frag) { i.code = msl ? frag_msl : frag_spv; i.code_size = msl ? frag_msl_len : frag_spv_len; } else { i.code = msl ? vert_msl : vert_spv; i.code_size = msl ? vert_msl_len : vert_spv_len; }
#ifdef _WIN32
    if (SDL_GetGPUShaderFormats(dev) & SDL_GPU_SHADERFORMAT_DXBC) { i.format = SDL_GPU_SHADERFORMAT_DXBC; i.code = frag ? dxbc(frag_hlsl, frag_hlsl_len, "ps_5_1", &i.code_size) : dxbc(vert_hlsl, vert_hlsl_len, "vs_5_1", &i.code_size); if (!i.code) return 0; }
#endif
    return SDL_CreateGPUShader(dev, &i);
}
/* for art.c: a device without a window, and the network's steps: conv.comp, then wino.comp's FORWARD, MULTIPLY, BACK. Returns what went wrong, or 0. */
const char *gpu_compute(SDL_GPUDevice **d, SDL_GPUComputePipeline *p[4]) {
    if (!(*d = SDL_CreateGPUDevice(FORMATS, getenv("RC_GPUDEBUG") != 0, 0))) return SDL_GetError(); SDL_GPUShaderFormat f = SDL_GetGPUShaderFormats(*d); int msl = (f & SDL_GPU_SHADERFORMAT_MSL) != 0;
    const struct { const unsigned char *msl, *spv, *hlsl; unsigned nm, ns, nh, x, y; } c[4] = {
#define C(n, x, y) {n##_msl, n##_spv, n##_hlsl, n##_msl_len, n##_spv_len, n##_hlsl_len, x, y}
        C(conv, 8, 8), C(forward, 10, 10), C(multiply, 60, 1), C(back, 10, 10)};
    for (int k = 0; k < 4; k++) { SDL_GPUComputePipelineCreateInfo i = {.entrypoint = msl ? "main0" : "main", .format = msl ? SDL_GPU_SHADERFORMAT_MSL : SDL_GPU_SHADERFORMAT_SPIRV, .code = msl ? c[k].msl : c[k].spv, .code_size = msl ? c[k].nm : c[k].ns,
            .num_readonly_storage_buffers = 1, .num_readwrite_storage_buffers = 2, .num_uniform_buffers = 1, .threadcount_x = c[k].x, .threadcount_y = c[k].y, .threadcount_z = 1};
#ifdef _WIN32
        if (f & SDL_GPU_SHADERFORMAT_DXBC) { i.format = SDL_GPU_SHADERFORMAT_DXBC; i.code = dxbc(c[k].hlsl, c[k].nh, "cs_5_1", &i.code_size); if (!i.code) return "its driver is too old"; }
#endif
        if (!(p[k] = SDL_CreateGPUComputePipeline(*d, &i))) return SDL_GetError(); }
    return 0;
}
static SDL_GPUTexture *texture(SDL_GPUTextureFormat f, int w, int h, int layers, SDL_GPUTextureUsageFlags u, SDL_GPUSampleCount s) {
    return SDL_CreateGPUTexture(dev, &(SDL_GPUTextureCreateInfo){.type = layers > 1 ? SDL_GPU_TEXTURETYPE_2D_ARRAY : SDL_GPU_TEXTURETYPE_2D, .format = f, .usage = u, .width = (Uint32)w, .height = (Uint32)h, .layer_count_or_depth = (Uint32)layers, .num_levels = 1, .sample_count = s});
}
int gpu_init(SDL_Window *w) {
    dev = SDL_CreateGPUDevice(FORMATS, getenv("RC_GPUDEBUG") != 0, 0); if (!dev) return bad("no device"); 
    window = w; if (w && !SDL_ClaimWindowForGPUDevice(dev, w)) return bad("window");
    fmt = SDL_GPU_TEXTUREFORMAT_R10G10B10A2_UNORM; if (!SDL_GPUTextureSupportsFormat(dev, fmt, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER)) fmt = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    if (!g_aa || !SDL_GPUTextureSupportsSampleCount(dev, fmt, aa)) aa = SDL_GPU_SAMPLECOUNT_1; fprintf(stderr, "graphics: %s, picture format %d, %d samples\n", SDL_GetGPUDeviceDriver(dev), fmt, 1 << aa);
    SDL_GPUShader *v = shader(0), *f = shader(1); if (!v || !f) return bad("shader");
    SDL_GPUVertexAttribute at[6]; for (Uint32 k = 0; k < 6; k++) at[k] = (SDL_GPUVertexAttribute){k, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, k*16};
    for (int k = 0; k < 2; k++) {
        SDL_GPUColorTargetBlendState b = {.enable_blend = true, .src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE, .dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE, .alpha_blend_op = SDL_GPU_BLENDOP_ADD,
            .src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE, .dst_color_blendfactor = k == P_OVER ? SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA : SDL_GPU_BLENDFACTOR_ONE, .color_blend_op = k == P_SUB ? SDL_GPU_BLENDOP_REVERSE_SUBTRACT : SDL_GPU_BLENDOP_ADD};
        pipe_[k] = SDL_CreateGPUGraphicsPipeline(dev, &(SDL_GPUGraphicsPipelineCreateInfo){.vertex_shader = v, .fragment_shader = f, .primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP,
            .vertex_input_state = {.vertex_buffer_descriptions = &(SDL_GPUVertexBufferDescription){0, sizeof(quad), SDL_GPU_VERTEXINPUTRATE_INSTANCE, 0}, .num_vertex_buffers = 1, .vertex_attributes = at, .num_vertex_attributes = 6},
            .multisample_state.sample_count = aa, .target_info = {.color_target_descriptions = &(SDL_GPUColorTargetDescription){fmt, b}, .num_color_targets = 1}});
        if (!pipe_[k]) return bad("pipeline");
    }
    SDL_ReleaseGPUShader(dev, v); SDL_ReleaseGPUShader(dev, f);
    atlas = texture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, PAGE, PAGE, LAYERS, SDL_GPU_TEXTUREUSAGE_SAMPLER, 0); big = texture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, BPAGE, BPAGE, g_blayers, SDL_GPU_TEXTUREUSAGE_SAMPLER, 0); lights = texture(SDL_GPU_TEXTUREFORMAT_R8_UNORM, LW, LH, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER, 0);
    smp = SDL_CreateGPUSampler(dev, &(SDL_GPUSamplerCreateInfo){.min_filter = SDL_GPU_FILTER_LINEAR, .mag_filter = SDL_GPU_FILTER_LINEAR, .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE, .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE}); return atlas && big && lights && smp ? 1 : bad("textures");
}
static scene *cs; static double tick = 1000.0/18; static Uint64 lastwhen; static u32 *soft; static int softw, softh, softnew, usesoft;
void gpu_soft(const u16 *p, int w, int h) { softw = w; softh = h; soft = realloc(soft, (size_t)(w*h)*4); for (int k = 0; k < w*h; k++) { u32 c = p[k], r = c >> 11, g = c >> 5 & 63, b = c & 31; soft[k] = (r << 3 | r >> 2) | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2) << 16 | 255u << 24; } softnew = 1; usesoft = 1; }
static void send(SDL_GPUCopyPass *cp, upload *u, int n) {
    size_t t = 0; for (int k = 0; k < n; k++) t += (size_t)((u[k].w + 2)*(u[k].h + 2))*4; if (!t) return;
    SDL_GPUTransferBuffer *b = SDL_CreateGPUTransferBuffer(dev, &(SDL_GPUTransferBufferCreateInfo){SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, (Uint32)t, 0}); if (!b) { bad("transfer"); return; } u32 *m = SDL_MapGPUTransferBuffer(dev, b, false); size_t o = 0;
    for (int k = 0; k < n; k++) { int w = u[k].w + 2, h = u[k].h + 2; u32 *d = m + o; memset(d, 0, (size_t)(w*h)*4); for (int y = 0; y < u[k].h; y++) memcpy(d + (y + 1)*w + 1, u[k].px + y*u[k].w, (size_t)u[k].w*4);
        SDL_UploadToGPUTexture(cp, &(SDL_GPUTextureTransferInfo){b, (Uint32)o*4, (Uint32)w, (Uint32)h}, &(SDL_GPUTextureRegion){.texture = u[k].big ? big : atlas, .layer = (Uint32)u[k].layer, .x = (Uint32)u[k].x - 1, .y = (Uint32)u[k].y - 1, .w = (Uint32)w, .h = (Uint32)h, .d = 1}, false); o += (size_t)(w*h); }
    SDL_UnmapGPUTransferBuffer(dev, b); SDL_ReleaseGPUTransferBuffer(dev, b);
}
static void grids(SDL_GPUCopyPass *cp, scene *s) {
    int h = s->ly + s->lrow; if (!h) return; SDL_GPUTransferBuffer *b = SDL_CreateGPUTransferBuffer(dev, &(SDL_GPUTransferBufferCreateInfo){SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, (Uint32)(LW*h), 0});
    memcpy(SDL_MapGPUTransferBuffer(dev, b, false), s->light, (size_t)(LW*h)); SDL_UnmapGPUTransferBuffer(dev, b);
    SDL_UploadToGPUTexture(cp, &(SDL_GPUTextureTransferInfo){b, 0, LW, (Uint32)h}, &(SDL_GPUTextureRegion){.texture = lights, .w = LW, .h = (Uint32)h, .d = 1}, false); SDL_ReleaseGPUTransferBuffer(dev, b);
}
/* Where the game's 800 x 600 picture lies in a picture of w x h. */
void gpu_view(int w, int h, float *s, float *x, float *y) { float gw = usesoft ? (float)softw : 800, gh = usesoft ? (float)softh : 600; *s = SDL_min((float)w/gw, (float)h/gh); *x = ((float)w - gw**s)/2; *y = ((float)h - gh**s)/2; }
typedef struct { int first, n, pipe, clip, free; float c[4]; } batch;     /* clip: to the 800 x 600 picture; free: anywhere (the pointer) */
/* tests: no newer picture from the game; the shader takes no short cuts; the moment between two steps of the game */
int g_hold, g_slow; float g_testt = -1;
static SDL_GPUTexture *draw(SDL_GPUCommandBuffer *cb, int w, int h, float mousex, float mousey) {
    g_vis = SDL_clamp(((float)w*600/(float)h - 800)/2, 0, (float)g_ext);
    static batch *bt; static int capb; int nb = 0; static quad *qs; static int capq; int nq = 0;
    if (w != tw || h != th) { if (ms) SDL_ReleaseGPUTexture(dev, ms); if (flat) SDL_ReleaseGPUTexture(dev, flat); tw = w; th = h; ms = aa ? texture(fmt, w, h, 1, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET, aa) : 0; flat = texture(fmt, w, h, 1, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, 0); }
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb); scene_lock(); scene *s = g_hold ? 0 : scene_take(); scene_poses(s ? s : cs); upload *u; int n = scene_uploads(&u); pointer pt = *scene_pointer(); scene_unlock();
    if (s) { cs = s; usesoft = 0; double d = (double)(s->when - lastwhen)/1e6; lastwhen = s->when; if (d > 25 && d < 120) tick += (d - tick)*.1; }
    send(cp, u, n); for (int k = 0; k < n; k++) free(u[k].px); free(u); if (s) { send(cp, s->up, s->nup); grids(cp, s); }
    if (usesoft && softnew) { softnew = 0; send(cp, &(upload){DYN, 1, 1, softw, softh, soft}, 1); }
    if (capq < (cs ? cs->n : 0) + 8) { capq = (cs ? cs->n : 0) + 512; qs = realloc(qs, (size_t)capq*sizeof *qs); bt = realloc(bt, (size_t)(capb = capq)*sizeof *bt); }
    if (usesoft) { qs[nq++] = (quad){0, 0, (float)softw, (float)softh, 1, 1, (float)softw, (float)softh, .a = 1, .lx = 1, .layer = DYN, .scale = 1}; bt[nb++] = (batch){0, 1, P_OVER, 0}; }
    else if (cs) { float t = (float)((double)(SDL_GetTicksNS() - cs->when)/1e6/tick); t = t > 1 || !g_smooth ? 1 : t; if (g_testt >= 0) t = g_testt;
        static int s_log = -1; if (s_log < 0) s_log = getenv("RC_TRACK") != 0; int trk = -1; if (s_log) for (int k = 0; k < cs->n; k++) if (cs->it[k].world && cs->it[k].q.sw == 40 && cs->it[k].q.sh == 59) { trk = k; break; }
        for (int k = 0; k < cs->n; k++) { item *i = &cs->it[k]; quad q = i->q; if (i->pose && t < .875f) q = cs->ps[i->pose - 1].q[(int)(t*4 + .5f)]; q.x += i->dx*(1 - t); q.y += i->dy*(1 - t);
            float c[4]; memcpy(c, i->clip, 16); if (i->panel) { float d = i->dx*(1 - t); if (i->panel != 1 || c[0] > -g_vis + .01f) c[0] += d; if (i->panel != 2 || c[2] < 800 + g_vis - .01f) c[2] += d; }
            if (k == trk && s_log) fprintf(stderr, "track %.1f ms x %.2f\n", (double)SDL_GetTicksNS()/1e6, q.x);
            int clip = !i->world; if (clip && (c[2] <= c[0] || c[3] <= c[1])) continue;
            if (!nb || bt[nb-1].pipe != i->pipe || bt[nb-1].clip != clip || (clip && memcmp(bt[nb-1].c, c, 16))) { bt[nb] = (batch){nq, 0, i->pipe, clip}; memcpy(bt[nb++].c, c, 16); } qs[nq++] = q; bt[nb-1].n++; }
        if (pt.on && mousex > -9999) { bt[nb++] = (batch){nq, pt.n, P_OVER, 0, 1}; for (int k = 0; k < pt.n; k++) { quad q = pt.q[k]; q.x += mousex; q.y += mousey; qs[nq++] = q; } } }
    if (nq) { if (nq > vcap) { if (vb) { SDL_ReleaseGPUBuffer(dev, vb); SDL_ReleaseGPUTransferBuffer(dev, vt); } vcap = nq + 1024; vb = SDL_CreateGPUBuffer(dev, &(SDL_GPUBufferCreateInfo){SDL_GPU_BUFFERUSAGE_VERTEX, (Uint32)vcap*sizeof(quad), 0}); vt = SDL_CreateGPUTransferBuffer(dev, &(SDL_GPUTransferBufferCreateInfo){SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, (Uint32)vcap*sizeof(quad), 0}); }
        memcpy(SDL_MapGPUTransferBuffer(dev, vt, true), qs, (size_t)nq*sizeof(quad)); SDL_UnmapGPUTransferBuffer(dev, vt); SDL_UploadToGPUBuffer(cp, &(SDL_GPUTransferBufferLocation){vt, 0}, &(SDL_GPUBufferRegion){vb, 0, (Uint32)nq*sizeof(quad)}, true); }
    SDL_EndGPUCopyPass(cp);
    float sc, ox, oy; gpu_view(w, h, &sc, &ox, &oy); float view[4] = {2*sc/(float)w, -2*sc/(float)h, 2*ox/(float)w - 1, 1 - 2*oy/(float)h}, opt[4] = {(float)(g_smooth != 0), (float)g_slow};
    SDL_PushGPUVertexUniformData(cb, 0, view, 16); SDL_PushGPUFragmentUniformData(cb, 0, opt, 16);
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &(SDL_GPUColorTargetInfo){.texture = ms ? ms : flat, .load_op = SDL_GPU_LOADOP_CLEAR, .clear_color = {0, 0, 0, 1}, .store_op = ms ? SDL_GPU_STOREOP_RESOLVE : SDL_GPU_STOREOP_STORE, .resolve_texture = ms ? flat : 0, .cycle = false}, 1, 0);
    if (nq) { SDL_BindGPUVertexBuffers(rp, 0, &(SDL_GPUBufferBinding){vb, 0}, 1);
        for (int k = 0; k < nb; k++) { SDL_BindGPUGraphicsPipeline(rp, pipe_[bt[k].pipe]); SDL_BindGPUFragmentSamplers(rp, 0, (SDL_GPUTextureSamplerBinding[]){{atlas, smp}, {lights, smp}, {big, smp}}, 3);
            float e = bt[k].clip ? 0 : (float)g_ext, x0 = SDL_max(ox - e*sc, 0), x1 = SDL_min(ox + (800 + e)*sc, (float)w); SDL_Rect r = {(int)x0, (int)oy, (int)SDL_ceilf(x1) - (int)x0, (int)SDL_ceilf(600*sc)};
            if (bt[k].clip && !usesoft && !bt[k].free) { float *c = bt[k].c, l = SDL_max(c[0], -ox/sc), u = SDL_clamp(c[1], 0, 600), e2 = SDL_min(c[2], ((float)w - ox)/sc), d = SDL_clamp(c[3], 0, 600);
                r.x = (int)SDL_roundf(ox + l*sc); r.y = (int)SDL_roundf(oy + u*sc); r.w = (int)SDL_ceilf(ox + e2*sc) - r.x; r.h = (int)SDL_ceilf(oy + d*sc) - r.y; if (r.w <= 0 || r.h <= 0) continue; }
            if (usesoft || bt[k].free) r = (SDL_Rect){0, 0, w, h}; if (r.x + r.w > w) r.w = w - r.x; if (r.y + r.h > h) r.h = h - r.y; SDL_SetGPUScissor(rp, &r); SDL_DrawGPUPrimitives(rp, 4, (Uint32)bt[k].n, 0, (Uint32)bt[k].first); } }
    SDL_EndGPURenderPass(rp); return flat;
}
void gpu_present(float mx, float my) {
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev); SDL_GPUTexture *sw; Uint32 w, h; if (!cb) return; if (!SDL_WaitAndAcquireGPUSwapchainTexture(cb, window, &sw, &w, &h) || !sw) { SDL_SubmitGPUCommandBuffer(cb); SDL_Delay(8); return; }
    SDL_GPUTexture *t = draw(cb, (int)w, (int)h, mx, my); SDL_BlitGPUTexture(cb, &(SDL_GPUBlitInfo){.source = {.texture = t, .w = w, .h = h}, .destination = {.texture = sw, .w = w, .h = h}, .load_op = SDL_GPU_LOADOP_DONT_CARE}); SDL_SubmitGPUCommandBuffer(cb);
}
/* Tests: n pictures as they are made for the screen, two on their way at a time; milliseconds each, and the slowest. */
double gpu_bench(int n, int w, int h, double *worst) { SDL_GPUFence *f[2] = {0}; Uint64 t0 = SDL_GetTicksNS(), last = t0; *worst = 0;
    for (int k = 0; k < n; k++) { SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev); draw(cb, w, h, 400, 300); if (f[k & 1]) { SDL_WaitForGPUFences(dev, true, &f[k & 1], 1); SDL_ReleaseGPUFence(dev, f[k & 1]); } f[k & 1] = SDL_SubmitGPUCommandBufferAndAcquireFence(cb); Uint64 t = SDL_GetTicksNS(); if (k > 5) *worst = SDL_max(*worst, (double)(t - last)/1e6); last = t; }
    for (int k = 0; k < 2; k++) if (f[k]) { SDL_WaitForGPUFences(dev, true, &f[k], 1); SDL_ReleaseGPUFence(dev, f[k]); } return (double)(SDL_GetTicksNS() - t0)/1e6/n; }
/* Tests: the picture as a file. */
int gpu_shot(const char *path, int w, int h, float mx, float my) {
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(dev); SDL_GPUTexture *t = draw(cb, w, h, mx, my), *r = texture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, w, h, 1, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, 0);
    SDL_BlitGPUTexture(cb, &(SDL_GPUBlitInfo){.source = {.texture = t, .w = (Uint32)w, .h = (Uint32)h}, .destination = {.texture = r, .w = (Uint32)w, .h = (Uint32)h}}); SDL_GPUTransferBuffer *b = SDL_CreateGPUTransferBuffer(dev, &(SDL_GPUTransferBufferCreateInfo){SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, (Uint32)(w*h*4), 0});
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb); SDL_DownloadFromGPUTexture(cp, &(SDL_GPUTextureRegion){.texture = r, .w = (Uint32)w, .h = (Uint32)h, .d = 1}, &(SDL_GPUTextureTransferInfo){b, 0, (Uint32)w, (Uint32)h}); SDL_EndGPUCopyPass(cp);
    SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(cb); SDL_WaitForGPUFences(dev, true, &f, 1); SDL_ReleaseGPUFence(dev, f);
    if (path) { u8 *p = SDL_MapGPUTransferBuffer(dev, b, false); SDL_Surface *s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, p, w*4), *x = SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGB24); if (!SDL_SavePNG(x, path)) bad("shot"); SDL_DestroySurface(s); SDL_DestroySurface(x); SDL_UnmapGPUTransferBuffer(dev, b); }
    SDL_ReleaseGPUTransferBuffer(dev, b); SDL_ReleaseGPUTexture(dev, r); return 1;
}
