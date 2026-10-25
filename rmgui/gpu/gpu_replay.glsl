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

float edge_coverage(float inside_distance, vec2 normal) {
    vec2 n = abs(normal);
    float a = max(n.x, n.y);
    float b = min(n.x, n.y);
    float reach = 0.5 * (a + b);
    if (inside_distance >= reach) return 1.0;
    if (inside_distance <= -reach) return 0.0;
    if (b < 0.0001) return clamp(inside_distance / max(a, 0.0001) + 0.5, 0.0, 1.0);
    float t = inside_distance + 0.5 * (a + b);
    vec4 q = max(vec4(t, t - a, t - b, t - a - b), vec4(0.0));
    return clamp((q.x * q.x - q.y * q.y - q.z * q.z + q.w * q.w) / (2.0 * a * b), 0.0, 1.0);
}
float circle_edge_area(vec2 a, vec2 b, float radius) {
    vec2 direction = b - a;
    float length_squared = dot(direction, direction);
    if (length_squared == 0.0) return 0.0;
    float projection = -dot(a, direction) / length_squared;
    float cross = a.x * direction.y - a.y * direction.x;
    float height_squared = radius * radius - cross * cross / length_squared;
    vec4 cuts = vec4(0.0, 0.0, 1.0, 1.0);
    if (height_squared > 0.0) {
        float reach = sqrt(height_squared / length_squared);
        cuts.yz = clamp(vec2(projection - reach, projection + reach), 0.0, 1.0);
    }
    float area = 0.0;
    for (int i = 0; i < 3; ++i) {
        if (cuts[i + 1] <= cuts[i]) continue;
        vec2 start = a + cuts[i] * direction;
        vec2 end = a + cuts[i + 1] * direction;
        vec2 middle = (start + end) * 0.5;
        float determinant = start.x * end.y - start.y * end.x;
        if (dot(middle, middle) < radius * radius)
            area += determinant * 0.5;
        else
            area += radius * radius * atan(determinant, dot(start, end)) * 0.5;
    }
    return area;
}
float circle_rect_area(vec2 centre, float radius, vec2 low, vec2 high) {
    if (radius <= 0.0 || any(lessThanEqual(high, low))) return 0.0;
    low -= centre;
    high -= centre;
    vec2 nearest = clamp(vec2(0.0), low, high);
    if (dot(nearest, nearest) >= radius * radius) return 0.0;
    float rectangle_area = (high.x - low.x) * (high.y - low.y);
    vec2 farthest = max(abs(low), abs(high));
    if (dot(farthest, farthest) <= radius * radius) return rectangle_area;
    vec2 a = low;
    vec2 b = vec2(high.x, low.y);
    vec2 c = high;
    vec2 d = vec2(low.x, high.y);
    float area = circle_edge_area(a, b, radius) + circle_edge_area(b, c, radius) +
        circle_edge_area(c, d, radius) + circle_edge_area(d, a, radius);
    return clamp(area, 0.0, rectangle_area);
}
float disc_coverage(vec2 centre, float radius) {
    if (radius <= 0.0) return 0.0;
    if (radius < 8.0)
        return circle_rect_area(centre, radius, pixel - 0.5, pixel + 0.5);
    vec2 delta = pixel - centre;
    float distance = length(delta);
    vec2 normal = distance > 0.0 ? delta / distance : vec2(1.0, 0.0);
    return edge_coverage(radius - distance, normal);
}
float rounded_distance(vec2 s, vec4 box, vec4 radii, out vec2 normal) {
    vec2 end = box.xy + box.zw;
    bvec2 far_side = greaterThanEqual(s * 2.0, box.xy + end);
    float radius = far_side.y ? (far_side.x ? radii.z : radii.w) :
        (far_side.x ? radii.y : radii.x);
    vec2 q = vec2(far_side.x ? s.x - end.x + radius : box.x + radius - s.x,
                  far_side.y ? s.y - end.y + radius : box.y + radius - s.y);
    vec2 positive = max(q, vec2(0.0));
    float corner_distance = length(positive);
    normal = corner_distance > 0.0 ? positive / corner_distance :
        (q.x > q.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0));
    return corner_distance + min(max(q.x, q.y), 0.0) - radius;
}
float rounded_coverage(vec4 box, vec4 radii) {
    if (any(lessThanEqual(box.zw, vec2(0.0)))) return 0.0;
    if (all(lessThan(radii, vec4(8.0)))) {
        vec2 low = max(pixel - 0.5, box.xy);
        vec2 high = min(pixel + 0.5, box.xy + box.zw);
        if (any(lessThanEqual(high, low))) return 0.0;
        float area = (high.x - low.x) * (high.y - low.y);
        for (int i = 0; i < 4; ++i) {
            float radius = radii[i];
            if (radius <= 0.0) continue;
            bvec2 far_side = bvec2(i == 1 || i == 2, i >= 2);
            vec2 centre = vec2(far_side.x ? box.x + box.z - radius : box.x + radius,
                far_side.y ? box.y + box.w - radius : box.y + radius);
            vec2 corner_low = max(low, vec2(far_side.x ? centre.x : box.x,
                far_side.y ? centre.y : box.y));
            vec2 corner_high = min(high, vec2(far_side.x ? box.x + box.z : centre.x,
                far_side.y ? box.y + box.w : centre.y));
            if (any(lessThanEqual(corner_high, corner_low))) continue;
            vec2 extent = corner_high - corner_low;
            area -= extent.x * extent.y -
                circle_rect_area(centre, radius, corner_low, corner_high);
        }
        return clamp(area, 0.0, 1.0);
    }
    vec2 normal;
    float distance = rounded_distance(pixel, box, radii, normal);
    return edge_coverage(-distance, normal);
}
vec4 polygon_point(int index) {
    int slot = int(config.w);
    return texelFetch(sampler2D(polygon_image, polygon_sampler),
        ivec2((slot % 64) * 16 + index, slot / 64), 0);
}
float polygon_coverage() {
    float orientation = config.y >= 3.0 ? polygon_point(0).z : 0.0;
    if (orientation == 0.0) return 0.0;
    vec2 vertices[20];
    vec2 clipped[20];
    vertices[0] = vec2(-0.5, -0.5);
    vertices[1] = vec2(0.5, -0.5);
    vertices[2] = vec2(0.5, 0.5);
    vertices[3] = vec2(-0.5, 0.5);
    int count = 4;
    for (int i = 0; i < 16; ++i) {
        if (i >= int(config.y)) break;
        int next = i + 1 == int(config.y) ? 0 : i + 1;
        vec2 a = polygon_point(i).xy - pixel;
        vec2 direction = polygon_point(next).xy - polygon_point(i).xy;
        float edge_length = length(direction);
        if (edge_length == 0.0) continue;
        vec2 normal = orientation * vec2(-direction.y, direction.x) / edge_length;
        float centre_distance = -dot(normal, a);
        float reach = 0.5 * (abs(normal.x) + abs(normal.y));
        if (centre_distance >= reach) continue;
        if (centre_distance <= -reach) return 0.0;
        int output_count = 0;
        vec2 previous = vertices[count - 1];
        float previous_distance = dot(normal, previous - a);
        for (int j = 0; j < 20; ++j) {
            if (j >= count) break;
            vec2 current = vertices[j];
            float current_distance = dot(normal, current - a);
            if ((previous_distance > 0.0 && current_distance < 0.0) ||
                (previous_distance < 0.0 && current_distance > 0.0)) {
                clipped[output_count++] = mix(previous, current,
                    previous_distance / (previous_distance - current_distance));
            }
            if (current_distance >= 0.0) clipped[output_count++] = current;
            previous = current;
            previous_distance = current_distance;
        }
        count = output_count;
        if (count < 3) return 0.0;
        for (int j = 0; j < 20; ++j) {
            if (j >= count) break;
            vertices[j] = clipped[j];
        }
    }
    float area = 0.0;
    vec2 previous = vertices[count - 1];
    for (int j = 0; j < 20; ++j) {
        if (j >= count) break;
        vec2 current = vertices[j];
        area += previous.x * current.y - previous.y * current.x;
        previous = current;
    }
    return clamp(abs(area) * 0.5, 0.0, 1.0);
}
int clip_line_polygon(inout vec2 vertices[8], int count, vec2 normal, float distance) {
    if (count == 0) return 0;
    vec2 clipped[8];
    int output_count = 0;
    vec2 previous = vertices[count - 1];
    float previous_distance = dot(normal, previous) + distance;
    for (int i = 0; i < 8; ++i) {
        if (i >= count) break;
        vec2 current = vertices[i];
        float current_distance = dot(normal, current) + distance;
        if ((previous_distance > 0.0 && current_distance < 0.0) ||
            (previous_distance < 0.0 && current_distance > 0.0))
            clipped[output_count++] = mix(previous, current,
                previous_distance / (previous_distance - current_distance));
        if (current_distance >= 0.0) clipped[output_count++] = current;
        previous = current;
        previous_distance = current_distance;
    }
    for (int i = 0; i < 8; ++i) {
        if (i >= output_count) break;
        vertices[i] = clipped[i];
    }
    return output_count;
}
float capsule_coverage(vec2 tangent, vec2 normal, float line_length, float half_width) {
    if (half_width <= 0.0) return 0.0;
    float along = dot(pixel - p0.xy, tangent);
    float side = dot(pixel - p0.xy, normal);
    float result = 0.0;
    for (int part = 0; part < 3; ++part) {
        vec2 vertices[8];
        vertices[0] = vec2(-0.5, -0.5);
        vertices[1] = vec2(0.5, -0.5);
        vertices[2] = vec2(0.5, 0.5);
        vertices[3] = vec2(-0.5, 0.5);
        int count = 4;
        if (part == 0) {
            count = clip_line_polygon(vertices, count, tangent, along);
            count = clip_line_polygon(vertices, count, -tangent, line_length - along);
            count = clip_line_polygon(vertices, count, normal, half_width + side);
            count = clip_line_polygon(vertices, count, -normal, half_width - side);
        } else {
            vec2 nearest = max(abs(pixel - (part == 1 ? p0.xy : p0.zw)) - 0.5, vec2(0.0));
            if (dot(nearest, nearest) >= half_width * half_width) continue;
            count = clip_line_polygon(vertices, count,
                part == 1 ? -tangent : tangent,
                part == 1 ? -along : along - line_length);
        }
        if (count < 3) continue;
        vec2 centre_offset = pixel - (part == 1 ? p0.xy : p0.zw);
        vec2 previous = vertices[count - 1];
        float area = 0.0;
        for (int i = 0; i < 8; ++i) {
            if (i >= count) break;
            vec2 current = vertices[i];
            if (part == 0)
                area += (previous.x * current.y - previous.y * current.x) * 0.5;
            else
                area += circle_edge_area(previous + centre_offset,
                    current + centre_offset, half_width);
            previous = current;
        }
        result += max(area, 0.0);
    }
    return clamp(result, 0.0, 1.0);
}
float line_coverage() {
    vec2 direction = p0.zw - p0.xy;
    float line_length = length(direction);
    float half_width = p1.x * 0.5;
    if (line_length == 0.0) return p1.y > 0.0 ? disc_coverage(p0.xy, half_width) : 0.0;
    vec2 tangent = direction / line_length;
    vec2 normal = vec2(-tangent.y, tangent.x);
    if (p1.y > 0.0 && half_width < 8.0)
        return capsule_coverage(tangent, normal, line_length, half_width);
    float along = dot(pixel - p0.xy, tangent);
    if (p1.y > 0.0 && (along < 0.0 || along > line_length))
        return disc_coverage(along < 0.0 ? p0.xy : p0.zw, half_width);
    float side = dot(pixel - p0.xy, normal);
    float result = edge_coverage(half_width - side, normal) -
                   edge_coverage(-half_width - side, normal);
    if (p1.y == 0.0)
        result *= edge_coverage(along, tangent) - edge_coverage(along - line_length, tangent);
    return clamp(result, 0.0, 1.0);
}
float coverage(int kind) {
    if (kind == 1) return disc_coverage(p0.xy, p0.z);
    if (kind == 2) return max(0.0, disc_coverage(p0.xy, p0.z) - disc_coverage(p0.xy, p0.w));
    if (kind == 3) return line_coverage();
    if (kind == 4) return polygon_coverage();
    if (kind == 5) return rounded_coverage(p0, vec4(p1.x));
    return 0.0;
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
        result = rounded_channels(result * texture_sample());
        result.a = rounded_alpha(rounded_alpha(result.a) * coverage(5));
        result.a = rounded_alpha(result.a * mask_coverage());
    } else if (kind == 6) {
        vec2 point = uv.xy + (pixel - rect.xy) * (uv.zw - uv.xy) / rect.zw;
        result.a = rounded_alpha(result.a * image_texel(ivec2(floor(point)), false).r);
    } else if (kind != 0) {
        float covered = coverage(kind);
        result.a = rounded_alpha(result.a * covered);
    }
    if (result.a == 0.0 && kind != 0 && image_info.w != 0.0) discard;
    frag_color = result;
}
@end
@program replay vs fs
