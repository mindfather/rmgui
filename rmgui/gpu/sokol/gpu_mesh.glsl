@vs vs
layout(binding=0) uniform mesh_vertex_params {
    mat4 world;
    mat4 normal_world;
    vec4 eye;
    vec4 camera_right;
    vec4 camera_up;
    vec4 camera_forward;
    vec4 destination;
    vec4 target;
    vec4 projection;
    vec4 uv_translation;
};
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec2 texcoord;
out vec3 world_normal;
out vec2 uv;
out float surface_depth;
void main() {
    vec3 relative = (world * vec4(position, 1.0)).xyz - eye.xyz;
    world_normal = (normal_world * vec4(normal, 0.0)).xyz;
    vec2 pixel = destination.xy + destination.zw * 0.5 +
        vec2(dot(relative, camera_right.xyz), -dot(relative, camera_up.xyz)) * projection.x;
    vec3 hull_normal = world_normal / max(max(abs(world_normal.x), abs(world_normal.y)), abs(world_normal.z));
    vec2 projected_normal = vec2(dot(hull_normal, camera_right.xyz),
                                 -dot(hull_normal, camera_up.xyz));
    float normal_length = length(projected_normal);
    if (normal_length > 0.0) {
        pixel += projected_normal / normal_length * projection.z;
    }
    gl_Position = vec4((pixel.x / target.x) * 2.0 - 1.0,
                      1.0 - (pixel.y / target.y) * 2.0,
                      dot(relative, camera_forward.xyz) * projection.y, 1.0);
    surface_depth = dot(relative, camera_forward.xyz);
    uv = texcoord + uv_translation.xy;
}
@end

@fs fs
layout(binding=1) uniform mesh_fragment_params {
    vec4 light;
    vec4 forward;
    vec4 right;
    vec4 up;
    vec4 thresholds;
    vec4 band_shadow;
    vec4 band_base;
    vec4 band_highlight;
    vec4 rim;
    vec4 material;
    vec4 outline;
    vec4 flags;
    vec4 atlas_step;
};
layout(binding=0) uniform texture2D atlas;
layout(binding=0) uniform sampler atlas_sampler;
in vec3 world_normal;
in vec2 uv;
in float surface_depth;
out vec4 frag_color;
vec3 decode_srgb(vec3 encoded) {
    return mix(encoded / 12.92, pow((encoded + 0.055) / 1.055, vec3(2.4)),
               greaterThan(encoded, vec3(0.04045)));
}
vec3 encode_srgb(vec3 linear_rgb) {
    vec3 value = clamp(linear_rgb, 0.0, 1.0);
    return mix(value * 12.92, 1.055 * pow(value, vec3(1.0 / 2.4)) - 0.055,
               greaterThan(value, vec3(0.0031308)));
}
vec4 atlas_texel(ivec2 index, ivec2 size, int modes) {
    index.x = (modes & 1) != 0 ? (index.x % size.x + size.x) % size.x :
        clamp(index.x, 0, size.x - 1);
    index.y = (modes & 2) != 0 ? (index.y % size.y + size.y) % size.y :
        clamp(index.y, 0, size.y - 1);
    vec4 texel = texelFetch(sampler2D(atlas, atlas_sampler), index, 0);
    return vec4(decode_srgb(texel.rgb), texel.a);
}
vec4 atlas_sample(vec2 coordinate) {
    if (flags.x < 1.5)
        return texture(sampler2D(atlas, atlas_sampler), coordinate);
    ivec2 size = textureSize(sampler2D(atlas, atlas_sampler), 0);
    int modes = int(atlas_step.w);
    coordinate.x = (modes & 1) != 0 ? coordinate.x - floor(coordinate.x) :
        clamp(coordinate.x, 0.0, 1.0);
    coordinate.y = (modes & 2) != 0 ? coordinate.y - floor(coordinate.y) :
        clamp(coordinate.y, 0.0, 1.0);
    vec2 pixel = coordinate * vec2(size);
    if ((modes & 4) == 0)
        return atlas_texel(ivec2(pixel), size, modes);
    pixel -= vec2(0.5);
    ivec2 base = ivec2(floor(pixel));
    vec2 fraction = pixel - vec2(base);
    vec4 top = atlas_texel(base, size, modes) * (1.0 - fraction.x) +
        atlas_texel(base + ivec2(1, 0), size, modes) * fraction.x;
    vec4 bottom = atlas_texel(base + ivec2(0, 1), size, modes) * (1.0 - fraction.x) +
        atlas_texel(base + ivec2(1, 1), size, modes) * fraction.x;
    return top * (1.0 - fraction.y) + bottom * fraction.y;
}
void main() {
    vec3 scaled_normal = world_normal / max(max(abs(world_normal.x), abs(world_normal.y)), abs(world_normal.z));
    vec3 n = normalize(scaled_normal);
    if (!gl_FrontFacing) n = -n;
    vec2 depth_slope = vec2(dFdx(surface_depth), -dFdy(surface_depth));
    vec4 color;
    if (flags.z > 0.5) {
        color = outline;
    } else if (thresholds.w > 0.5) {
        float x = dot(n, right.xyz), y = dot(n, up.xyz);
        vec2 delta = vec2(x + 0.22, y - 0.26);
        float radius2 = dot(delta, delta);
        vec3 band = radius2 < 0.28 ? band_highlight.rgb :
                    (radius2 < 0.82 ? band_base.rgb : band_shadow.rgb);
        vec2 spot = vec2((x + 0.34) / 0.15, (y - 0.40) / 0.20);
        vec2 spot2 = vec2((x + 0.06) / 0.065, (y - 0.60) / 0.075);
        bool white = dot(spot, spot) <= 1.0 || dot(spot2, spot2) <= 1.0;
        float highlight = thresholds.w > 1.5 ? 1.0 : 0.78;
        color = vec4(white ? vec3(highlight) : band, 1.0);
    } else {
        vec4 texel = flags.x > 0.5 ? atlas_sample(uv) : vec4(1.0);
        if (atlas_step.z > 0.5) {
            float alpha = texel.a;
            alpha = max(alpha, atlas_sample(uv + vec2(-2.0 * atlas_step.x, 0.0)).a);
            alpha = max(alpha, atlas_sample(uv + vec2( 2.0 * atlas_step.x, 0.0)).a);
            alpha = max(alpha, atlas_sample(uv + vec2(0.0, -2.0 * atlas_step.y)).a);
            alpha = max(alpha, atlas_sample(uv + vec2(0.0,  2.0 * atlas_step.y)).a);
            color = vec4(1.0, 1.0, 1.0, alpha);
        } else {
            float illumination = dot(n, light.xyz);
            vec3 band = illumination < thresholds.x ? band_shadow.rgb :
                        (illumination < thresholds.y ? band_base.rgb : band_highlight.rgb);
            vec3 texture_rgb = flags.x > 1.5 ? texel.rgb : decode_srgb(texel.rgb);
            vec3 linear_rgb = clamp(material.rgb * texture_rgb * band, 0.0, 1.0);
            if (thresholds.z > 0.0 && 1.0 - abs(dot(n, forward.xyz)) >= thresholds.z)
                linear_rgb = clamp(linear_rgb + rim.rgb, 0.0, 1.0);
            color = vec4(linear_rgb, flags.y > 0.5 ? material.a * texel.a : 1.0);
        }
    }
    if (color.a <= 0.0) discard;
    if (flags.w > 1.5 && flags.w < 3.5) {
        frag_color = flags.w < 2.5 ? vec4(n, outline.x) : vec4(surface_depth, depth_slope, 1.0);
        return;
    }
    if (flags.w > 3.5) {
        frag_color = vec4(color.rgb * color.a, color.a);
        return;
    }
    if (flags.w > 0.5) color.rgb = encode_srgb(color.rgb);
    else if (atlas_step.w >= 8.0 && flags.y < 0.5) {
        vec3 encoded_byte = floor(encode_srgb(color.rgb) * 255.0 + 0.5) / 255.0;
        color.rgb = decode_srgb(encoded_byte);
    }
    frag_color = color;
}
@end

@program mesh vs fs
