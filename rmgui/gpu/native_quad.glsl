@vs native_quad_vs
layout(binding=0) uniform native_vertex_params { vec4 target; };
in vec2 corner;
in vec4 instance_rect;
in vec4 instance_clip;
in vec4 instance_uv;
in vec4 instance_tint;
in uint instance_flags;
in vec4 instance_p0;
out vec2 device_position;
flat out vec4 shape;
flat out vec4 clip_rect;
flat out vec4 glyph_uv;
flat out vec4 tint;
flat out vec4 params;
flat out float kind;
void main() {
    vec2 lo=max(instance_rect.xy,instance_clip.xy);
    vec2 hi=min(instance_rect.xy+instance_rect.zw,instance_clip.zw);
    vec2 p=mix(lo,max(lo,hi),corner);
    device_position=p;
    shape=instance_rect; clip_rect=instance_clip;
    glyph_uv=instance_uv; tint=instance_tint; params=instance_p0;
    kind=mod(float(instance_flags),256.0);
    gl_Position=vec4(p.x/target.x*2.0-1.0,(1.0-p.y/target.y*2.0)*target.z,0.0,1.0);
}
@end

@fs native_quad_fs
layout(binding=1) uniform native_fragment_params { vec4 atlas_extent; };
layout(binding=0) uniform texture2D glyph_atlas;
layout(binding=0) uniform sampler glyph_sampler;
in vec2 device_position;
flat in vec4 shape;
flat in vec4 clip_rect;
flat in vec4 glyph_uv;
flat in vec4 tint;
flat in vec4 params;
flat in float kind;
out vec4 frag_color;
void main() {
    vec2 p=device_position;
    if (p.x<clip_rect.x || p.y<clip_rect.y || p.x>=clip_rect.z || p.y>=clip_rect.w) discard;
    vec2 local=p-shape.xy;
    float coverage=1.0;
    if (kind==1.0) {
        if (local.x>=1.0 && local.y>=1.0 && local.x<shape.z-1.0 && local.y<shape.w-1.0) discard;
    } else if (kind==2.0 && params.x>0.0) {
        // The recorded radius is anchored at integer device sample centers.
        vec2 q=max(abs(local-shape.zw*0.5)-(shape.zw*0.5-vec2(params.x))+vec2(0.5),vec2(0.0));
        float distance=length(q)-params.x;
        float width=max(length(vec2(dFdx(distance),dFdy(distance))),0.0001);
        if (q.x>0.0 && q.y>0.0) coverage=clamp(0.5-distance/width,0.0,1.0);
    } else if (kind==3.0) {
        vec2 uv=(glyph_uv.xy+local/shape.zw*glyph_uv.zw)/atlas_extent.xy;
        coverage=texture(sampler2D(glyph_atlas,glyph_sampler),uv).r;
    }
    frag_color=vec4(tint.rgb,tint.a*coverage);
}
@end
