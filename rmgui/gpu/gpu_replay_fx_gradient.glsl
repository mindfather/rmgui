@module rmgui_gradient
@vs vs
layout(binding=0) uniform gradient_vertex { vec4 target; vec4 bounds; };
layout(location=0) in vec2 corner;
out vec2 pixel;
void main() {
    pixel = bounds.xy + corner * bounds.zw;
    gl_Position = vec4(pixel.x * 2.0 / target.x - 1.0,
        (1.0 - pixel.y * 2.0 / target.y) * target.z, 0.0, 1.0);
}
@end
@fs fs
layout(binding=1) uniform gradient_fragment {
    ivec4 origin_bits;
    ivec4 delta_bits;
    ivec4 options_bits;
    ivec4 stop_bits[16];
};
#define origin uvec4(origin_bits)
#define delta uvec4(delta_bits)
#define options uvec4(options_bits)
uvec4 stop_at(int i) { return uvec4(stop_bits[i]); }
in vec2 pixel;
out vec4 frag_color;
uvec4 addw(uvec4 a, uvec4 b) {
    uvec4 s = a + b;
    uint c = uint(s.x < a.x);
    uint old = s.y; s.y += c;
    c = uint(old < a.y || s.y < old);
    old = s.z; s.z += c;
    c = uint(old < a.z || s.z < old);
    s.w += c;
    return s;
}
uvec4 negw(uvec4 a) { return addw(~a, uvec4(1u,0u,0u,0u)); }
uvec4 subw(uvec4 a, uvec4 b) { return addw(a, negw(b)); }
bool lessw(uvec4 a, uvec4 b) {
    if (a.w != b.w) return a.w < b.w;
    if (a.z != b.z) return a.z < b.z;
    if (a.y != b.y) return a.y < b.y;
    return a.x < b.x;
}
uvec4 halfw(uvec4 a) {
    return uvec4((a.x >> 1u) | (a.y << 31u),
        (a.y >> 1u) | (a.z << 31u), (a.z >> 1u) | (a.w << 31u), a.w >> 1u);
}
uvec2 product(uint a, uint b) {
    uint a0 = a & 65535u, a1 = a >> 16u;
    uint b0 = b & 65535u, b1 = b >> 16u;
    uint low = a0*b0;
    uint middle = a1*b0+(low >> 16u);
    uint high = middle >> 16u;
    middle = (middle & 65535u)+a0*b1;
    return uvec2((middle << 16u) | (low & 65535u),a1*b1+high+(middle >> 16u));
}
uvec4 mulw(uvec4 a, uint b) {
    uvec2 x = product(a.x,b), y = product(a.y,b), z = product(a.z,b);
    uvec4 p = addw(uvec4(x,0u,0u),uvec4(0u,y,0u));
    return addw(p,uvec4(0u,0u,z.x,z.y+a.w*b));
}
uvec4 signed32(uint a) {
    uint s = (a & 0x80000000u) != 0u ? 0xffffffffu : 0u;
    return uvec4(a,s,s,s);
}
uvec4 coordinate(uint p, uint o) {
    return subw(uvec4((p << 16u) | 32768u,p >> 16u,0u,0u),signed32(o));
}
uint quotient(uvec4 n, uvec4 d) {
    uint q = 0u;
    for (int i=16; i>=0; --i) {
        uint candidate = q | (1u << uint(i));
        if (!lessw(n,mulw(d,candidate))) q = candidate;
    }
    return q;
}
uint linear_pos(uvec4 x, uvec4 y) {
    uvec4 dx = mulw(x,delta.x), dy = mulw(y,delta.y);
    if (delta.z != 0u) dx = negw(dx);
    if (delta.w != 0u) dy = negw(dy);
    uvec4 dotp = addw(dx,dy);
    uvec4 len = addw(mulw(uvec4(delta.x,0u,0u,0u),delta.x),
        mulw(uvec4(delta.y,0u,0u,0u),delta.y));
    if ((dotp.w & 0x80000000u) != 0u) return 0u;
    if (!lessw(dotp,len)) return 65535u;
    return quotient(addw(mulw(dotp,65535u),halfw(len)),len);
}
int normalized(uvec4 v, uint radius) {
    bool negative = (v.w & 0x80000000u) != 0u;
    uvec4 magnitude = negative ? negw(v) : v;
    uvec4 n = mulw(magnitude,65536u);
    uvec4 half_radius = uvec4(radius/2u,0u,0u,0u);
    uvec4 d = uvec4(radius,0u,0u,0u);
    if (!negative) return int(quotient(addw(n,half_radius),d));
    if (lessw(n,half_radius)) return 0;
    n = subw(n,half_radius);
    return -int(quotient(addw(n,uvec4(radius-1u,0u,0u,0u)),d));
}
uint radial_pos(uvec4 x, uvec4 y) {
    uvec4 ax = (x.w & 0x80000000u) != 0u ? negw(x) : x;
    uvec4 ay = (y.w & 0x80000000u) != 0u ? negw(y) : y;
    if (!lessw(ax,uvec4(delta.x,0u,0u,0u)) ||
        !lessw(ay,uvec4(delta.y,0u,0u,0u))) return 65535u;
    int nx = normalized(x,delta.x), ny = normalized(y,delta.y);
    uint ux = uint(abs(nx)), uy = uint(abs(ny));
    uvec4 square = addw(mulw(uvec4(ux,0u,0u,0u),ux),
        mulw(uvec4(uy,0u,0u,0u),uy));
    uint root = 0u;
    for (int i=16; i>=0; --i) {
        uint candidate = root | (1u << uint(i));
        if (!lessw(square,mulw(uvec4(candidate,0u,0u,0u),candidate))) root = candidate;
    }
    return root >= 65536u ? 65535u : (root*65535u+32768u) >> 16u;
}
uvec4 unpack_color(uint c) {
    return uvec4(c & 255u,(c >> 8u) & 255u,(c >> 16u) & 255u,c >> 24u);
}
uvec4 stop_color(uint pos) {
    if (pos < stop_at(0).x) return unpack_color(stop_at(0).y);
    int index = 0;
    for (int i=1; i<16; ++i) {
        if (uint(i) < options.y && stop_at(i).x <= pos) index = i;
    }
    uvec4 a = unpack_color(stop_at(index).y);
    if (uint(index+1) == options.y || stop_at(index).x == pos) return a;
    uvec4 b = unpack_color(stop_at(index+1).y);
    uint d = stop_at(index+1).x-stop_at(index).x, f = pos-stop_at(index).x;
    uint wa = (d-f)*a.a, wb = f*b.a, alpha = wa+wb;
    if (alpha == 0u) return uvec4(0u);
    return uvec4((wa*a.rgb+wb*b.rgb+uvec3(alpha/2u))/alpha,(alpha+d/2u)/d);
}
void main() {
    uvec4 x = coordinate(uint(pixel.x),origin.x);
    uvec4 y = coordinate(uint(pixel.y),origin.y);
    uint pos = options.x == 0u ? linear_pos(x,y) : radial_pos(x,y);
    uvec4 color = stop_color(pos);
    if (color.a == 0u && options.z == 0u) discard;
    frag_color = vec4(color)/255.0;
}
@end
@program gradient vs fs
