#version 450
layout(location=0) in vec2 uv; layout(location=1) in vec2 lp; layout(location=2) flat in vec4 src; layout(location=3) flat in vec4 tint; layout(location=4) flat in vec4 grid; layout(location=5) flat in vec4 misc; layout(location=6) flat in vec3 mul;
layout(set=2, binding=0) uniform sampler2DArray atlas; layout(set=2, binding=1) uniform sampler2D lights; layout(set=2, binding=2) uniform sampler2DArray big;
layout(set=3, binding=0) uniform Opt { vec4 opt; };         // x: 0 = plain pixels, 1 = smooth
layout(location=0) out vec4 col;
vec4 get(ivec2 p) { return any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, ivec2(src.zw))) ? vec4(0) : texelFetch(atlas, ivec3(ivec2(src.xy) + p, int(misc.x)), 0); }
vec4 spline(float f) { float g = 1 - f; return vec4(g*g*g, 4 - 3*f*f*(2 - f), 4 - 3*g*g*(2 - g), f*f*f)/6; }
float light() {
    if (grid.z == 0) return grid.x;
    vec2 q = clamp(lp, vec2(0), grid.zw - 1); ivec2 i = ivec2(q); vec2 f = q - vec2(i); ivec2 o = ivec2(grid.xy), e = ivec2(grid.zw) - 1;
    bool cellbig = grid.w > 2; float s = 0; vec4 wx = opt.x > 0 && cellbig ? spline(f.x) : vec4(0, 1 - f.x, f.x, 0), wy = opt.x > 0 && cellbig ? spline(f.y) : vec4(0, 1 - f.y, f.y, 0);
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) { float w = wx[x]*wy[y]; if (w > 0) s += w*texelFetch(lights, o + clamp(i + ivec2(x, y) - 1, ivec2(0), e), 0).r; }
    return s*255.0/256.0;
}
float luma(vec4 c) { return dot(c.rgb, vec3(.5, 1, .5)); }
vec2 dir = vec2(0); float len = 0;
void edge(float w, float a, float b, float c, float d, float e) {      // which way the picture runs here: b left, c middle, d right, a up, e down (as in AMD's FSR 1)
    float dc = d - c, cb = c - b, m = max(abs(dc), abs(cb)), dx = d - b; dir.x += dx*w; float l = m > 0 ? clamp(abs(dx)/m, 0, 1) : 0; len += l*l*w;
    float ec = e - c, ca = c - a; m = max(abs(ec), abs(ca)); float dy = e - a; dir.y += dy*w; l = m > 0 ? clamp(abs(dy)/m, 0, 1) : 0; len += l*l*w;
}
void main() {
    if (misc.y == 1) { col = tint; gl_SampleMask[0] = 15; return; }
    vec2 dx = dFdx(uv), dy = dFdy(uv);
    vec2 p = uv - .5; ivec2 o = ivec2(floor(p)); vec2 f = p - vec2(o); vec4 c[16]; float m = 0, soft = 0; vec4 r;
    if (misc.w > 1) {       // redrawn art: averaged over the screen pixel; the layer has a see-through pixel around each picture
        r = vec4(0); for (int k = 0; k < 9; k++) { vec2 t = uv + dx*(float(k%3) - 1)/3 + dy*(float(k/3) - 1)/3; r += textureLod(big, vec3((src.xy + clamp(t, vec2(-.5), src.zw + .5))/4096.0, misc.x), 0); }
        r /= 9; m = 1; soft = 1; }
    else if (opt.x == 0) { r = get(ivec2(floor(uv))); m = 1; soft = 1; }
    else {
        // Nothing at all in the four nearest pixels: nothing to see here, and no need for the rest. The neighbours on the screen must agree, they want the slope of m.
        if (opt.y == 0) {
        vec4 n = max(max(get(o), get(o + ivec2(1, 0))), max(get(o + ivec2(0, 1)), get(o + ivec2(1, 1)))); float full = max(max(n.r, n.g), max(n.b, n.a)) > 0 ? 1 : 0;
        if (full + abs(dFdxFine(full)) + abs(dFdyFine(full)) == 0) discard; }
        vec4 wx = spline(f.x), wy = spline(f.y);
        // Written out, no array read by a loop's counter: a Direct3D compiler (vkd3d's) gets that wrong.
        float l[16];
#define ALL(F) F(0) F(1) F(2) F(3) F(4) F(5) F(6) F(7) F(8) F(9) F(10) F(11) F(12) F(13) F(14) F(15)
#define TAKE(k) c[k] = get(o + ivec2(k & 3, k >> 2) - 1); l[k] = luma(c[k]); m += wx[k & 3]*wy[k >> 2]*c[k].a; if (c[k].a > .01 && c[k].a < .99 || c[k].a <= .01 && l[k] > .02) soft = 1;
        ALL(TAKE)
        edge((1-f.x)*(1-f.y), l[1], l[4], l[5], l[6], l[9]); edge(f.x*(1-f.y), l[2], l[5], l[6], l[7], l[10]); edge((1-f.x)*f.y, l[5], l[8], l[9], l[10], l[13]); edge(f.x*f.y, l[6], l[9], l[10], l[11], l[14]);
        float dl = dot(dir, dir); vec2 d = dl < 1.0/32768 ? vec2(1, 0) : dir/sqrt(dl); len = len*.5; len *= len;
        float str = 1/max(abs(d.x), abs(d.y)); vec2 l2 = vec2(1 + (str - 1)*len, 1 - .5*len); float lob = .5 + (.25 - .04 - .5)*len, clp = 1/lob;
        vec4 s = vec4(0), lo = vec4(9), hi = vec4(-9); float ws = 0;
#define TAP(k) { vec2 v = vec2(k & 3, k >> 2) - 1 - f; v = vec2(dot(v, d), dot(v, vec2(-d.y, d.x)))*l2; float q = min(dot(v, v), clp), wb = .4*q - 1, wc = lob*q - 1; wb *= wb; wc *= wc; float w = (1.5625*wb - .5625)*wc; s += w*c[k]; ws += w; }
        TAP(1) TAP(2) TAP(4) TAP(5) TAP(6) TAP(7) TAP(8) TAP(9) TAP(10) TAP(11) TAP(13) TAP(14)
#define NEAR(k) if (soft != 0 || c[k].a >= .5) { lo = min(lo, c[k]); hi = max(hi, c[k]); }
        NEAR(5) NEAR(6) NEAR(9) NEAR(10)
        if (soft > 0) { r = clamp(s/ws, lo, hi); m = 1; }
        else { r = s.a > .05 ? s/s.a : vec4(0); r = hi.a > 0 ? clamp(r, lo, hi) : clamp(r, 0, 1); r.a = 1; }
    }
    // Hard outlines are cut per sample along a smooth curve, so neighbouring tiles still meet without a gap.
    float gx = dFdx(m), gy = dFdy(m), e = m - .5; int mask = 15;
    if (soft == 0) { mask = (e + gx*-.125 + gy*-.375 > 0 ? 1 : 0) | (e + gx*.375 + gy*-.125 > 0 ? 2 : 0) | (e + gx*-.375 + gy*.125 > 0 ? 4 : 0) | (e + gx*.125 + gy*.375 > 0 ? 8 : 0); if (mask == 0) discard; }
    gl_SampleMask[0] = mask;
    if (misc.y == 2) { col = vec4(tint.rgb*r.a, r.a); return; }    // shadow
    float L = light();
    vec3 k = min(r.rgb*mul*L + tint.rgb*r.a, vec3(1));
    col = vec4(k, r.a)*tint.a;
}
