@module rmgui_replay
@vs vs
layout(binding=0) uniform vertex_params { vec4 target; };
layout(location=0) in vec2 corner;
layout(location=1) in vec4 instance_rect;
layout(location=2) in vec4 instance_color;
layout(location=3) in vec4 instance_uv;
layout(location=4) in vec4 instance_p0;
layout(location=5) in vec4 instance_p1;
layout(location=6) in vec4 instance_p2;
layout(location=7) in vec4 instance_config;
layout(location=8) in vec4 instance_image_info;
layout(location=9) in vec4 instance_mask_info;
out vec2 pixel;
flat out vec4 rect;
flat out vec4 color;
flat out vec4 uv;
flat out vec4 p0;
flat out vec4 p1;
flat out vec4 p2;
flat out vec4 config;
flat out vec4 image_info;
flat out vec4 mask_info;
void main() {
    pixel = instance_rect.xy + corner * instance_rect.zw;
    gl_Position = vec4(pixel.x * 2.0 / target.x - 1.0,
        (1.0 - pixel.y * 2.0 / target.y) * target.z, 0.0, 1.0);
    rect = instance_rect;
    color = instance_color;
    uv = instance_uv;
    p0 = instance_p0;
    p1 = instance_p1;
    p2 = instance_p2;
    config = instance_config;
    image_info = instance_image_info;
    mask_info = instance_mask_info;
}
@end

@fs fs
layout(binding=0) uniform texture2D image;
layout(binding=1) uniform texture2D mask_image;
layout(binding=0) uniform sampler image_sampler;
layout(binding=1) uniform sampler mask_sampler;
layout(binding=2) uniform texture2D polygon_image;
layout(binding=2) uniform sampler polygon_sampler;
in vec2 pixel;
flat in vec4 rect;
flat in vec4 color;
flat in vec4 uv;
flat in vec4 p0;
flat in vec4 p1;
flat in vec4 p2;
flat in vec4 config;
flat in vec4 image_info;
flat in vec4 mask_info;
out vec4 frag_color;

uvec2 wide_product(uint a, uint b) {
    uint low = (a & 65535u) * (b & 65535u);
    uint middle = (a >> 16u) * (b & 65535u) + (low >> 16u);
    uint high = middle >> 16u;
    middle = (a & 65535u) * (b >> 16u) + (middle & 65535u);
    return uvec2((middle << 16u) | (low & 65535u),
        (a >> 16u) * (b >> 16u) + high + (middle >> 16u));
}
bool wide_less(uvec2 a, uvec2 b) {
    return a.y < b.y || (a.y == b.y && a.x < b.x);
}
bool product_greater(int a, int b, int c, int d) {
    bool negative_a = (a < 0) != (b < 0) && a != 0 && b != 0;
    bool negative_b = (c < 0) != (d < 0) && c != 0 && d != 0;
    if (negative_a != negative_b) return negative_b;
    uvec2 x = wide_product(uint(abs(a)), uint(abs(b)));
    uvec2 y = wide_product(uint(abs(c)), uint(abs(d)));
    return negative_a ? wide_less(x, y) : wide_less(y, x);
}
bool circle_inside(ivec2 delta, int radius) {
    if (radius <= 0 || any(greaterThanEqual(abs(delta), ivec2(radius)))) return false;
    uvec2 x = wide_product(uint(abs(delta.x)), uint(abs(delta.x)));
    uvec2 y = wide_product(uint(abs(delta.y)), uint(abs(delta.y)));
    uint low = x.x + y.x;
    uvec2 sum = uvec2(low, x.y + y.y + uint(low < x.x));
    return wide_less(sum, wide_product(uint(radius), uint(radius)));
}
int floor_divide(int value, int denominator) {
    int quotient = value / denominator;
    return quotient - int(value < 0 && value % denominator != 0);
}
ivec2 disc_span(ivec2 centre, int radius, int sy) {
    int dy = sy - centre.y;
    if (radius <= 0 || abs(dy) >= radius) return ivec2(1, 0);
    uint low = 0u;
    uint high = uint(radius - 1);
    uvec2 squared = wide_product(uint(radius), uint(radius));
    uvec2 vertical = wide_product(uint(abs(dy)), uint(abs(dy)));
    uint remainder = squared.x - vertical.x;
    squared = uvec2(remainder, squared.y - vertical.y - uint(squared.x < vertical.x));
    remainder = squared.x - 1u;
    squared = uvec2(remainder, squared.y - uint(squared.x == 0u));
    uint guess = min(uint(sqrt(float(squared.y) * 4294967296.0 + float(squared.x))), high);
    for (int correction = 0; correction < 2; ++correction) {
        bool at = circle_inside(ivec2(int(guess), dy), radius);
        bool next = circle_inside(ivec2(int(guess + 1u), dy), radius);
        if (at && !next) { low = high = guess; break; }
        if (at) ++guess;
        else if (guess > 0u) --guess;
    }
    for (int bit = 0; bit < 24; ++bit) {
        if (low >= high) break;
        uint middle = low + (high - low + 1u) / 2u;
        if (circle_inside(ivec2(int(middle), dy), radius)) low = middle;
        else high = middle - 1u;
    }
    int reach = int(low);
    return ivec2(-floor_divide(-(centre.x - reach - 8), 16),
        floor_divide(centre.x + reach - 8, 16) + 1);
}
vec4 polygon_point(int index) {
    int slot = int(config.w) + index;
    return texelFetch(sampler2D(polygon_image, polygon_sampler),
        ivec2(slot % 1024, slot / 1024), 0);
}
bool edge_inside(ivec2 a, ivec2 direction, int orientation, int sx, int sy) {
    return product_greater(orientation * direction.x, sy - a.y,
        orientation * direction.y, sx - a.x);
}
int polygon_pixel_class() {
    int orientation = int(polygon_point(0).z);
    ivec2 origin = ivec2(floor(pixel)) * 256;
    ivec2 a = ivec2(polygon_point(int(config.y) - 1).xy);
    bool full = true;
    for (int i = 0; i < int(config.y); ++i) {
        ivec2 b = ivec2(polygon_point(i).xy);
        ivec2 direction = b - a;
        if (any(notEqual(direction, ivec2(0)))) {
            ivec2 coefficient = orientation * ivec2(-direction.y, direction.x);
            ivec2 nearest = origin + ivec2(coefficient.x < 0 ? 248 : 8,
                coefficient.y < 0 ? 248 : 8);
            if (!edge_inside(a, direction, orientation, nearest.x, nearest.y)) {
                full = false;
                ivec2 farthest = origin * 2 + 256 - nearest;
                if (!edge_inside(a, direction, orientation, farthest.x, farthest.y)) return -1;
            }
        }
        a = b;
    }
    return full ? 1 : 0;
}
ivec2 polygon_span(int sy, int first, int last) {
    int orientation = int(polygon_point(0).z);
    if (orientation == 0) return ivec2(1, 0);
    ivec2 span = ivec2(first, last);
    ivec2 a = ivec2(polygon_point(int(config.y) - 1).xy);
    for (int i = 0; i < int(config.y); ++i) {
        ivec2 b = ivec2(polygon_point(i).xy);
        ivec2 direction = b - a;
        if (any(notEqual(direction, ivec2(0)))) {
            int coefficient = -orientation * direction.y;
            if (coefficient == 0) {
                if (!edge_inside(a, direction, orientation, 0, sy)) return ivec2(1, 0);
            } else {
                float crossing = (float(a.x) +
                    float(direction.x) * float(sy - a.y) / float(direction.y) - 8.0) / 16.0;
                int guess = int(clamp(floor(crossing) + 1.0, float(first), float(last)));
                int lo = first, hi = last;
                bool increasing = coefficient > 0;
                for (int correction = 0; correction < 2; ++correction) {
                    bool at = edge_inside(a, direction, orientation, guess * 16 + 8, sy);
                    bool before = edge_inside(a, direction, orientation, (guess - 1) * 16 + 8, sy);
                    if ((increasing && at && !before) || (!increasing && !at && before)) {
                        lo = hi = guess;
                        break;
                    }
                    guess = clamp(guess + ((at == increasing) ? -1 : 1), first, last);
                }
                for (int bit = 0; bit < 23; ++bit) {
                    if (lo >= hi) break;
                    int middle = lo + (hi - lo) / 2;
                    bool at = edge_inside(a, direction, orientation, middle * 16 + 8, sy);
                    if (at == increasing) hi = middle; else lo = middle + 1;
                }
                if (increasing) span.x = max(span.x, lo);
                else span.y = min(span.y, lo);
            }
        }
        if (span.x >= span.y) return ivec2(1, 0);
        a = b;
    }
    return span;
}
ivec2 span_hull(ivec2 a, ivec2 b) {
    if (b.x >= b.y) return a;
    if (a.x >= a.y) return b;
    return ivec2(min(a.x, b.x), max(a.y, b.y));
}
int span_count(ivec2 span, int first) {
    return max(0, min(span.y, first + 16) - max(span.x, first));
}
int disc_samples(ivec2 centre, int radius) {
    ivec2 low = ivec2(floor(pixel)) * 256 + 8 - centre;
    ivec2 high = low + 240;
    ivec2 farthest = max(abs(low), abs(high));
    if (circle_inside(farthest, radius)) return 256;
    ivec2 nearest = max(max(low, -high), ivec2(0));
    if (!circle_inside(nearest, radius)) return 0;
    int first = int(floor(pixel.x)) * 16;
    int y = int(floor(pixel.y)) * 256;
    int count = 0;
    for (int j = 0; j < 16; ++j)
        count += span_count(disc_span(centre, radius, y + j * 16 + 8), first);
    return count;
}
bool rounded_inside(ivec2 point, ivec2 low, ivec2 high, int radius) {
    if (any(lessThanEqual(point, low)) || any(greaterThanEqual(point, high))) return false;
    ivec2 delta = max(max(low + radius - point, point - high + radius), ivec2(0));
    return radius == 0 || circle_inside(delta, radius);
}
int rounded_samples(vec4 box, float radius) {
    ivec2 low = ivec2(box.xy * 256.0);
    ivec2 high = ivec2((box.xy + box.zw) * 256.0);
    int r = int(radius * 256.0);
    ivec2 origin = ivec2(floor(pixel)) * 256;
    if (rounded_inside(origin + 8, low, high, r) &&
        rounded_inside(origin + ivec2(248, 8), low, high, r) &&
        rounded_inside(origin + ivec2(8, 248), low, high, r) &&
        rounded_inside(origin + 248, low, high, r)) return 256;
    int count = 0;
    for (int j = 0; j < 16; ++j) {
        int sy = origin.y + 16 * j + 8;
        if (sy <= low.y || sy >= high.y) continue;
        ivec2 span;
        if (r == 0) {
            span = ivec2(floor_divide(low.x - 8, 16) + 1,
                -floor_divide(-(high.x - 8), 16));
        } else {
            int cy = clamp(sy, low.y + r, high.y - r);
            span = disc_span(ivec2(low.x + r, cy), r, sy);
            if (span.x >= span.y) continue;
            span.y += (high.x - low.x - 2 * r) / 16;
        }
        count += span_count(span, origin.x / 16);
    }
    return count;
}
int coverage_samples(int kind) {
    if (kind == 5) return rounded_samples(p0, p1.x);
    ivec2 centre = ivec2(p0.xy * 256.0);
    int outer = int(p0.z * 256.0), inner = int(p0.w * 256.0);
    if (kind == 1) return disc_samples(centre, outer);
    if (kind == 2) return disc_samples(centre, outer) - disc_samples(centre, inner);
    int classification = polygon_pixel_class();
    if (classification > 0) return 256;
    if (classification < 0 && (kind != 3 || p1.y == 0.0)) return 0;
    int first = int(floor(pixel.x)) * 16;
    int y = int(floor(pixel.y)) * 256;
    int count = 0;
    for (int j = 0; j < 16; ++j) {
        int sy = y + j * 16 + 8;
        ivec2 span;
        bool caps = kind == 3 && p1.y > 0.0;
        span = polygon_span(sy, caps ? -2097152 : first, caps ? 2097152 : first + 16);
        if (caps) {
            int radius = int(p1.x * 128.0);
            span = span_hull(span, disc_span(centre, radius, sy));
            span = span_hull(span, disc_span(ivec2(p0.zw * 256.0), radius, sy));
        }
        count += span_count(span, first);
    }
    return count;
}
float rounded_alpha(float alpha) { return floor(alpha * 255.0 + 0.5) / 255.0; }
vec4 rounded_channels(vec4 value) { return floor(value * 255.0 + 0.5) / 255.0; }
vec4 image_texel(ivec2 point, bool transparent) {
    ivec2 extent = ivec2(image_info.xy);
    if (transparent) {
        ivec2 source_extent = min(extent, ivec2(p1.zw));
        if (any(lessThan(point, ivec2(0))) || any(greaterThanEqual(point, source_extent)))
            return vec4(0.0);
    }
    point = clamp(point, ivec2(0), extent - 1);
    if (image_info.z > 0.0) point.y = int(image_info.z) - 1 - point.y;
    return texelFetch(sampler2D(image, image_sampler), point, 0);
}
vec4 bilinear(vec2 point, bool premultiplied, bool transparent) {
    vec2 pos = point - 0.5;
    ivec2 base = ivec2(floor(pos));
    vec2 weight = fract(pos);
    vec4 a = image_texel(base, transparent);
    vec4 b = image_texel(base + ivec2(1, 0), transparent);
    vec4 c = image_texel(base + ivec2(0, 1), transparent);
    vec4 d = image_texel(base + ivec2(1, 1), transparent);
    if (premultiplied) {
        weight = floor(weight * 256.0) / 256.0;
        vec4 top = rounded_channels(mix(a, b, weight.x));
        vec4 bottom = rounded_channels(mix(c, d, weight.x));
        return rounded_channels(mix(top, bottom, weight.y));
    }
    if (!premultiplied) { a.rgb *= a.a; b.rgb *= b.a; c.rgb *= c.a; d.rgb *= d.a; }
    vec4 result = mix(mix(a, b, weight.x), mix(c, d, weight.x), weight.y);
    if (!premultiplied && result.a > 0.0) result.rgb /= result.a;
    return result;
}
uint integer_map(uint offset, uint source, uint destination, bool nearest) {
    if (source == 0u) return 0u;
    uint quotient = 0u;
    uint remainder = 0u;
    if (offset <= 0xffffffffu / source) {
        uint product = offset * source;
        quotient = product / destination;
        remainder = product % destination;
    } else {
        for (int bit = 31; bit >= 0; --bit) {
            quotient *= 2u;
            remainder = remainder * 2u + ((source >> uint(bit)) & 1u) * offset;
            quotient += remainder / destination;
            remainder %= destination;
        }
    }
    if (nearest && remainder >= destination - destination / 2u) ++quotient;
    return quotient;
}
uint floor_map(uint offset, uint source, uint destination) {
    return integer_map(offset, source, destination, false);
}
float source_axis(float offset, float source, float destination, bool corner_anchor) {
    if (corner_anchor)
        return destination <= 1.0 ? 0.0 :
            float(integer_map(uint(offset), uint(source - 1.0), uint(destination - 1.0), true));
    return float(floor_map(uint(offset), uint(source), uint(destination)));
}
vec4 filter_axis(float source, float destination, float offset) {
    if (source > 2.0 * destination) {
        float low = offset * source / destination;
        float high = (offset + 1.0) * source / destination;
        return vec4(floor(low), ceil(high) - floor(low), low, high);
    }
    float centre = clamp((offset + 0.5) * source / destination - 0.5, 0.0, source - 1.0);
    float far_weight = floor(fract(centre) * 65536.0 + 0.5) / 65536.0;
    float first = floor(centre);
    if (far_weight == 1.0) { first += 1.0; far_weight = 0.0; }
    return vec4(first, far_weight == 0.0 ? 1.0 : 2.0, far_weight, -1.0);
}
float filter_weight(vec4 axis, int tap) {
    if (axis.w < 0.0) return tap == 0 ? 1.0 - axis.z : axis.z;
    float position = axis.x + float(tap);
    return max(0.0, min(position + 1.0, axis.w) - max(position, axis.z));
}
vec4 filtered_sample() {
    vec2 source = uv.zw - uv.xy;
    vec2 offset = floor(pixel) - rect.xy;
    vec4 x = filter_axis(source.x, rect.z, offset.x);
    vec4 y = filter_axis(source.y, rect.w, offset.y);
    if (x.y == 1.0 && y.y == 1.0)
        return image_texel(ivec2(uv.xy + vec2(x.x, y.x)), false);
    vec4 sum = vec4(0.0);
    float total = 0.0;
    for (int j = 0; j < 8; ++j) {
        if (float(j) >= y.y) break;
        float wy = filter_weight(y, j);
        for (int i = 0; i < 8; ++i) {
            if (float(i) >= x.y) break;
            float weight = wy * filter_weight(x, i);
            if (weight == 0.0) continue;
            ivec2 point = ivec2(uv.xy + vec2(x.x + float(i), y.x + float(j)));
            vec4 sample_color = image_texel(point, false);
            sum += vec4(sample_color.rgb * sample_color.a, sample_color.a) * weight;
            total += weight;
        }
    }
    if (sum.a == 0.0) return vec4(0.0);
    return rounded_channels(vec4(sum.rgb / sum.a, sum.a / total));
}
vec4 texture_sample() {
    vec2 point = uv.xy + (pixel - rect.xy) * (uv.zw - uv.xy) / rect.zw;
    int mode = int(p1.y);
    if (mode == 5) return filtered_sample();
    if (mode != 0) {
        vec2 offset = floor(pixel) - rect.xy;
        point = uv.xy + vec2(
            source_axis(offset.x, uv.z - uv.x, rect.z, mode == 1 || mode == 3),
            source_axis(offset.y, uv.w - uv.y, rect.w, mode == 1 || mode == 4)) + 0.5;
    }
    point = clamp(point, uv.xy + 0.5, uv.zw - 0.5);
    return config.z > 0.0 && mode == 0 ? rounded_channels(bilinear(point, false, false)) : image_texel(ivec2(floor(point)), false);
}
float mask_coverage() {
    if (mask_info.w == 0.0) return 1.0;
    ivec2 offset = ivec2(floor(pixel)) - ivec2(p2.xy);
    ivec2 extent = ivec2(p2.zw);
    if (any(lessThan(offset, ivec2(0))) || any(greaterThanEqual(offset, extent))) return 0.0;
    ivec2 point = ivec2(
        floor_map(uint(offset.x), uint(mask_info.x), uint(extent.x)),
        floor_map(uint(offset.y), uint(mask_info.y), uint(extent.y)));
    if (mask_info.z > 0.0) point.y = int(mask_info.z) - 1 - point.y;
    return texelFetch(sampler2D(mask_image, mask_sampler), point, 0).r;
}
uint byte_fraction(uint value, uint numerator, uint denominator) {
    uint quotient = 0u;
    uint remainder = 0u;
    for (int bit = 7; bit >= 0; --bit) {
        quotient *= 2u;
        if (remainder >= denominator - remainder) {
            remainder -= denominator - remainder;
            ++quotient;
        } else remainder *= 2u;
        if (((value >> uint(bit)) & 1u) != 0u) {
            if (remainder >= denominator - numerator) {
                remainder -= denominator - numerator;
                ++quotient;
            } else remainder += numerator;
        }
    }
    return quotient;
}
vec4 vertical_gradient() {
    uint numerator = uint(p0.x) | (uint(p0.y) << 16u);
    uint denominator = uint(p0.z) | (uint(p0.w) << 16u);
    numerator += uint(floor(pixel.y) - rect.y);
    ivec3 delta = ivec3(p1.xyz);
    ivec3 channels = ivec3(floor(color.rgb * 255.0 + 0.5));
    for (int i = 0; i < 3; ++i) {
        int step = int(byte_fraction(uint(abs(delta[i])), numerator, denominator));
        channels[i] += delta[i] < 0 ? -step : step;
    }
    return vec4(vec3(channels) / 255.0, 1.0);
}
vec4 shade_sample() {
    uvec4 source = uvec4(floor(texture_sample() * 255.0 + 0.5));
    uint luminance = (source.r * 54u + source.g * 183u + source.b * 19u) / 256u;
    uvec4 high = uvec4(floor(color * 255.0 + 0.5));
    uvec4 low = uvec4(p0);
    uint numerator = luminance, denominator = 255u;
    if (p1.z == 3.0) {
        low = luminance <= 128u ? low : uvec4(p2);
        high = luminance <= 128u ? uvec4(p2) : high;
        numerator = luminance <= 128u ? luminance : luminance - 128u;
        denominator = luminance <= 128u ? 128u : 127u;
    }
    uvec4 ramp = (low * (denominator - numerator) + high * numerator + denominator / 2u) / denominator;
    ramp.a = (source.a * ramp.a + 127u) / 255u;
    return vec4(ramp) / 255.0;
}
void main() {
    int kind = int(config.x);
    vec4 result = color;
    if (kind == 8) {
        result = vertical_gradient();
    } else if (kind == 9) {
        result = shade_sample();
    } else if (kind == 7) {
        vec2 point = vec2(dot(p0.xy, pixel), dot(p0.zw, pixel)) + p1.xy;
        float margin = config.z > 0.0 ? 0.5 : 0.0;
        if (any(lessThan(point, vec2(-margin))) || any(greaterThanEqual(point, p1.zw + margin))) discard;
        result = rounded_channels(result * (config.z > 0.0 ? bilinear(point, true, true) : image_texel(ivec2(floor(point)), true)));
    } else if (kind == 5) {
        uvec4 ink = uvec4(floor(result * 255.0 + 0.5));
        uvec4 sampled = uvec4(floor(texture_sample() * 255.0 + 0.5));
        uvec4 tinted = (ink * sampled + 127u) / 255u;
        result = vec4(tinted) / 255.0;
        uint alpha = tinted.a;
        alpha = (alpha * uint(coverage_samples(5)) + 128u) / 256u;
        alpha = (alpha * uint(floor(mask_coverage() * 255.0 + 0.5)) + 127u) / 255u;
        result.a = float(alpha) / 255.0;
    } else if (kind == 6) {
        vec2 point = uv.xy + (pixel - rect.xy) * (uv.zw - uv.xy) / rect.zw;
        result.a = rounded_alpha(result.a * image_texel(ivec2(floor(point)), false).r);
    } else if (kind != 0) {
        uint alpha = uint(floor(result.a * 255.0 + 0.5));
        result.a = float((alpha * uint(coverage_samples(kind)) + 128u) / 256u) / 255.0;
    }
    if (result.a == 0.0 && kind != 0 && image_info.w != 0.0) discard;
    frag_color = result;
}
@end
@program replay vs fs
