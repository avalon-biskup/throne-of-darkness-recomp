#version 450
layout(location=0) in vec4 at; layout(location=1) in vec4 src; layout(location=2) in vec4 tint; layout(location=3) in vec4 grid; layout(location=4) in vec4 cell; layout(location=5) in vec4 misc;
layout(set=1, binding=0) uniform View { vec4 view; };      // scale, offset: game pixels to -1..1
layout(location=0) out vec2 uv; layout(location=1) out vec2 lp; layout(location=2) flat out vec4 osrc; layout(location=3) flat out vec4 otint; layout(location=4) flat out vec4 ogrid; layout(location=5) flat out vec4 omisc; layout(location=6) flat out vec3 omul;
void main() {
    vec2 c = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
    vec2 pad = misc.y == 0 || misc.y == 2 ? misc.w/src.zw : vec2(0); vec2 t = mix(-pad, 1 + pad, c);         // art gets one more pixel around it for smooth edges
    vec2 p = at.xy + t*at.zw; p.x += misc.z*(1 - t.y);
    uv = t*src.zw; lp = grid.z > 0 ? (t*at.zw + cell.xy)/cell.zw : vec2(0);
    osrc = src; otint = tint; ogrid = grid; omisc = misc; omul = grid.z == 0 && grid.w == 1 ? cell.xyz : vec3(1);
    gl_Position = vec4(p*view.xy + view.zw, 0, 1);
}
