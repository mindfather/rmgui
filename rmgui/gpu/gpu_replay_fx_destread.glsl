@vs dest_vs
void main() {
    vec2 p = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
@end
@fs dest_fs
layout(binding=0) uniform dest_params {
    vec4 extent;
    vec4 region;
    vec4 tint;
    vec4 control;
};
layout(binding=0) uniform texture2D source;
layout(binding=1) uniform texture2D destination;
layout(binding=0) uniform sampler nearest_sampler;
out vec4 frag_color;
ivec4 pixel_bytes(vec4 value) {
    return ivec4(floor(value * 255.0 + 0.5));
}
ivec4 rounded_div255(ivec4 n) {
    ivec4 v = n + ivec4(128);
    return (v + (v >> 8)) >> 8;
}
void main() {
    ivec2 q = ivec2(gl_FragCoord.xy);
    int mode = int(control.x);
    if (mode == 0) { frag_color = tint; return; }
    ivec2 top = ivec2(q.x, int(extent.y) - 1 - q.y);
    ivec2 p = top + ivec2(region.xy);
    if (mode == 1) {
        if (any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, ivec2(extent.zw)))) {
            frag_color = vec4(0); return;
        }
        if (control.y > 0.0) p.y = int(control.y) - 1 - p.y;
        frag_color = texelFetch(sampler2D(source, nearest_sampler), p, 0);
        return;
    }
    ivec4 s = pixel_bytes(texelFetch(sampler2D(source, nearest_sampler), q, 0));
    ivec4 d = pixel_bytes(texelFetch(sampler2D(destination, nearest_sampler), q, 0));
    ivec4 result;
    if (mode == 2) {
        result = rounded_div255(ivec4(s.rgb, 255) * s.a + d * (255 - s.a));
    } else if (mode == 3) {
        result = s + rounded_div255(d * (255 - s.a));
    } else {
        result = min(ivec4(255), s + d);
    }
    frag_color = vec4(result) / 255.0;
}
@end
@program destread dest_vs dest_fs
