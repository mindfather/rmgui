@module rmgui_fx_rounded
@vs vs
layout(binding=0) uniform vertex_params { vec4 target; vec4 bounds; };
layout(location=0) in vec2 corner;
out vec2 pixel;
void main() {
    pixel = bounds.xy + corner * bounds.zw;
    gl_Position = vec4(pixel.x * 2.0 / target.x - 1.0,
        (1.0 - pixel.y * 2.0 / target.y) * target.z, 0.0, 1.0);
}
@end
@fs fs
layout(binding=1) uniform rounded_params {
    vec4 shape_rect;
    vec4 shape_radii;
    vec4 ink;
    vec4 settings;
};
in vec2 pixel;
out vec4 frag_color;
uvec2 add64(uvec2 a, uvec2 b) {
    uint lo = a.x + b.x;
    return uvec2(lo, a.y + b.y + uint(lo < a.x));
}
bool less64(uvec2 a, uvec2 b) {
    return a.y < b.y || (a.y == b.y && a.x < b.x);
}
uvec2 mul32(uint a, uint b) {
    uint al = a & 65535u, ah = a >> 16u;
    uint bl = b & 65535u, bh = b >> 16u;
    uint low = al * bl;
    uint mid = ah * bl + (low >> 16u);
    uint carry = mid >> 16u;
    mid = (mid & 65535u) + al * bh;
    return uvec2((mid << 16u) | (low & 65535u), ah * bh + carry + (mid >> 16u));
}
uvec2 scale64(uvec2 a, uint b) {
    uvec2 p = mul32(a.x, b);
    p.y += a.y * b;
    return p;
}
uvec2 square(int x) { uint a = uint(abs(x)); return mul32(a, a); }
uvec2 squares(ivec2 p) { return add64(square(p.x), square(p.y)); }
int corner_radius(ivec4 box, ivec4 radii, ivec2 p, out ivec2 q) {
    bool right = 2 * p.x >= box.x + box.z;
    bool bottom = 2 * p.y >= box.y + box.w;
    int corner_index = bottom ? (right ? 2 : 3) : (right ? 1 : 0);
    int radius = radii[corner_index];
    q = ivec2(right ? p.x - box.z + radius : box.x + radius - p.x,
        bottom ? p.y - box.w + radius : box.y + radius - p.y);
    return radius;
}
bool inside(ivec4 box, ivec4 radii, ivec2 p) {
    if (p.x <= box.x || p.x >= box.z || p.y <= box.y || p.y >= box.w) return false;
    ivec2 q;
    int radius = corner_radius(box, radii, p, q);
    if (q.x <= 0 || q.y <= 0) return true;
    return less64(squares(q), square(radius));
}
bool whole(ivec4 box, ivec4 radii, ivec2 p) {
    return inside(box, radii, p + ivec2(8, 8)) &&
        inside(box, radii, p + ivec2(248, 8)) &&
        inside(box, radii, p + ivec2(8, 248)) &&
        inside(box, radii, p + ivec2(248, 248));
}
uint stroke(ivec4 box, ivec4 radii, ivec2 p, int width, uint alpha) {
    if (width == 0) return 0u;
    ivec4 inner = box + ivec4(width, width, -width, -width);
    ivec4 inner_radii = max(radii - ivec4(width), ivec4(0));
    if (whole(inner, inner_radii, p)) return 0u;
    bool full = whole(box, radii, p);
    if (full && (p.x + 248 <= inner.x || p.x + 8 >= inner.z ||
        p.y + 248 <= inner.y || p.y + 8 >= inner.w)) return alpha;
    uint coverage = 0u;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            ivec2 sample_point = p + ivec2(16 * x + 8, 16 * y + 8);
            coverage += uint((full || inside(box, radii, sample_point)) &&
                !inside(inner, inner_radii, sample_point));
        }
    }
    return (alpha * coverage + 128u) / 256u;
}
int distance_q8(ivec4 box, ivec4 radii, ivec2 p, int b) {
    ivec2 q;
    int radius = corner_radius(box, radii, p, q);
    if (q.x <= 0 || q.y <= 0) {
        int d = max(q.x, q.y) - radius;
        return d > 0 && d < b ? d : -1;
    }
    uvec2 sum = squares(q);
    if (!less64(square(radius), sum) || !less64(sum, square(radius + b))) return -1;
    int low = 0, high = b;
    for (int i = 0; i < 14 && low + 1 < high; ++i) {
        int mid = low + (high - low) / 2;
        if (!less64(sum, square(radius + mid))) low = mid;
        else high = mid;
    }
    if (!less64(squares(2 * q), square(2 * (radius + low) + 1))) ++low;
    return low;
}
uint glow(ivec4 box, ivec4 radii, ivec2 p, int b, uint alpha) {
    int d = distance_q8(box, radii, p + ivec2(128), b);
    if (d < 0 || d >= b) return 0u;
    if (((uint(b) | uint(d)) & 63u) == 0u && b <= 16384 && alpha <= 255u) {
        uint rb = uint(b) >> 6u, rd = uint(d) >> 6u;
        uint denominator = rb * rb * rb;
        uint delta = rb - rd;
        uint numerator = delta * delta * (rb + 2u * rd) * alpha;
        return (numerator + denominator / 2u) / denominator;
    }
    uvec2 denominator = scale64(mul32(uint(b), uint(b)), uint(b));
    uvec2 numerator = scale64(mul32(uint(b - d), uint(b - d)), uint(b + 2 * d));
    numerator = scale64(numerator, alpha);
    numerator = add64(numerator, uvec2((denominator.x >> 1u) | (denominator.y << 31u), denominator.y >> 1u));
    uint quotient = 0u;
    for (uint bit = 128u; bit != 0u; bit >>= 1u) {
        uint candidate = quotient | bit;
        if (!less64(numerator, scale64(denominator, candidate))) quotient = candidate;
    }
    return quotient;
}
bool frame_inside(ivec4 rect, int radius, ivec2 p) {
    ivec2 local = p - rect.xy;
    if (local.x < 0 || local.y < 0 || local.x >= rect.z || local.y >= rect.w) return false;
    int edge = min(local.y, rect.w - 1 - local.y), inset = 0;
    if (edge < radius) {
        uint squared = uint(radius * radius - (radius - edge) * (radius - edge));
        int low = 0, high = radius + 1;
        for (int i = 0; i < 15 && low + 1 < high; ++i) {
            int mid = low + (high - low) / 2;
            if (uint(mid * mid) <= squared) low = mid; else high = mid;
        }
        inset = radius - low;
    }
    return local.x >= inset && local.x < rect.z - inset;
}
void main() {
    ivec4 rect = ivec4(shape_rect);
    ivec4 box = ivec4(rect.xy, rect.xy + rect.zw) * 256;
    ivec4 radii = ivec4(shape_radii) * 256;
    ivec2 p = ivec2(floor(pixel));
    uint alpha = uint(ink.a);
    int kind = int(settings.x), value = int(settings.y);
    if (kind == 0) alpha = stroke(box, radii, p * 256, value, alpha);
    else if (kind == 2 && frame_inside(rect, int(shape_radii.x), p)) { }
    else if (value > 0) alpha = glow(box, radii, p * 256, value * 256, alpha);
    else alpha = 0u;
    if (alpha == 0u) discard;
    frag_color = vec4(ink.rgb, float(alpha)) / 255.0;
}
@end
@program rounded vs fs
