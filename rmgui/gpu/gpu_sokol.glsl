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
layout(binding=0) uniform texture2D image;
layout(binding=0) uniform sampler image_sampler;
in vec2 uv;
in vec4 color;
out vec4 frag_color;
void main() {
    frag_color = texture(sampler2D(image, image_sampler), uv) * color;
}
@end

@program quad vs fs
