@vs vs
layout(binding=0) uniform quad_params {
    vec4 dst;
    vec4 uv_rect;
    vec4 target;
    vec4 tint;
};
layout(location=0) in vec2 corner;
out vec2 uv;
out vec4 color;
void main() {
    vec2 pixel = dst.xy + corner * dst.zw;
    gl_Position = vec4(pixel.x * 2.0 / target.x - 1.0,
                      (1.0 - pixel.y * 2.0 / target.y) * target.z, 0.0, 1.0);
    uv = uv_rect.xy + corner * uv_rect.zw;
    color = tint;
}
@end

@fs fs
layout(binding=1) uniform sample_params {
    vec4 sample_dst;
    vec4 sample_src;
    vec4 sample_image;
    vec4 sample_pass;
};
layout(binding=0) uniform texture2D image;
layout(binding=0) uniform sampler image_sampler;
in vec2 uv;
in vec4 color;
out vec4 frag_color;
void main() {
    if (sample_image.z != 0.0) {
        frag_color = texture(sampler2D(image, image_sampler), uv) * color;
    } else {
        vec2 device = gl_FragCoord.xy;
        if (sample_pass.y == 0.0) {
            device.y = sample_pass.x - device.y;
        }
        vec2 center = floor(device) + vec2(0.5);
        if (sample_pass.z != 0.0) {
            uvec2 local = uvec2(center - sample_dst.xy);
            uvec2 denominator = 2u * uvec2(sample_dst.zw);
            uvec2 numerator = (2u * local + uvec2(1u)) * uvec2(sample_src.zw);
            uvec2 quotient = numerator / denominator;
            uvec2 texel = uvec2(sample_src.xy) + quotient;
            if (sample_image.w != 0.0) {
                texel.y = uint(sample_image.y) - uint(sample_src.y) - quotient.y -
                          (numerator.y % denominator.y != 0u ? 1u : 0u);
            }
            frag_color = texelFetch(sampler2D(image, image_sampler), ivec2(texel), 0) * color;
        } else {
            vec2 source = sample_src.xy +
                          ((center - sample_dst.xy) * sample_src.zw) / sample_dst.zw;
            if (sample_image.w != 0.0) {
                source.y = sample_image.y - source.y;
            }
            vec2 texel = clamp(floor(source), vec2(0.0), sample_image.xy - vec2(1.0));
            frag_color = texelFetch(sampler2D(image, image_sampler), ivec2(texel), 0) * color;
        }
    }
}
@end

@program quad vs fs
