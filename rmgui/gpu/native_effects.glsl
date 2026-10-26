@vs native_effects_vs
layout(binding=0) uniform native_effects_vertex_params { vec4 target; };
in vec2 corner;
in vec4 instance_rect;
in vec4 instance_uv;
in vec4 instance_tint;
in uint instance_flags;
in vec4 instance_p0;
in vec4 instance_p1;
out vec2 local_position;
flat out vec4 mask_mapping;
flat out vec4 tint;
flat out uint flags;
flat out vec4 argument0;
flat out vec4 argument1;
void main() {
    local_position=corner*instance_rect.zw;
    mask_mapping=instance_uv; tint=instance_tint; flags=instance_flags;
    argument0=instance_p0; argument1=instance_p1;
    vec2 p=instance_rect.xy+local_position;
    gl_Position=vec4(p.x/target.x*2.0-1.0,(1.0-p.y/target.y*2.0)*target.z,0.0,1.0);
}
@end

@fs native_effects_fs
layout(binding=1) uniform native_effects_fragment_params {
    vec4 source_extent;
    vec4 mask_extent;
    vec4 orientation;
};
layout(binding=0) uniform texture2D effects_source_image;
layout(binding=1) uniform texture2D effects_mask_image;
layout(binding=0) uniform sampler effects_source_sampler;
layout(binding=1) uniform sampler effects_mask_sampler;
in vec2 local_position;
flat in vec4 mask_mapping;
flat in vec4 tint;
flat in uint flags;
flat in vec4 argument0;
flat in vec4 argument1;
out vec4 frag_color;
float coverage(vec2 pixel, bool nearest) {
    if (any(lessThan(pixel,vec2(0.0))) || any(greaterThanEqual(pixel,mask_extent.zw))) return 0.0;
    if (nearest) pixel=floor(pixel)+vec2(0.5);
    pixel=clamp(pixel,vec2(0.5),mask_extent.zw-vec2(0.5));
    vec2 uv=pixel/mask_extent.xy;
    if (orientation.y>0.0) uv.y=1.0-uv.y;
    return textureLod(sampler2D(effects_mask_image,effects_mask_sampler),uv,0.0).r;
}
float relief_coverage(ivec2 device_pixel) {
    ivec2 extent=ivec2(mask_mapping.zw);
    if (any(lessThan(device_pixel,ivec2(0))) || any(greaterThanEqual(device_pixel,extent)))
        return 0.0;
    ivec2 pixel=device_pixel*ivec2(mask_extent.zw)/extent;
    return coverage(vec2(pixel)+vec2(0.5),false);
}
void main() {
    uint kind=flags&255u;
    uint blend=(flags>>8u)&255u;
    vec4 color=tint;
    if (kind==0u || kind==5u) {
        vec2 pixel=mod(argument0.xy+floor(local_position),source_extent.zw)+vec2(0.5);
        vec2 uv=pixel/source_extent.xy;
        if (orientation.x>0.0) uv.y=1.0-uv.y;
        color=textureLod(sampler2D(effects_source_image,effects_source_sampler),uv,0.0);
        if (kind==5u) {
            vec2 other_pixel=mod(argument1.xy+floor(local_position),mask_extent.zw)+vec2(0.5);
            vec2 other_uv=other_pixel/mask_extent.xy;
            if (orientation.y>0.0) other_uv.y=1.0-other_uv.y;
            vec4 other=textureLod(sampler2D(effects_mask_image,effects_mask_sampler),other_uv,0.0);
            color=blend==2u ? color+other : other+color*(1.0-other.a);
        } else if (argument1.x>0.0)
            color*=coverage(mask_mapping.xy+floor(local_position)*mask_mapping.zw,true);
    } else if (kind==1u) {
        ivec2 pixel=ivec2(mask_mapping.xy)+ivec2(floor(local_position));
        float here=relief_coverage(pixel);
        float other=relief_coverage(pixel+ivec2(argument0.xy));
        color.a*=max(here-other,0.0);
    } else if (kind==3u) {
        vec2 span=argument0.zw-argument0.xy;
        float length_squared=dot(span,span);
        float along=length_squared>0.0 ? clamp(dot(local_position-argument0.xy,span)/length_squared,0.0,1.0) : 0.0;
        float distance=length(local_position-argument0.xy-span*along);
        color.a*=clamp(1.0-distance,0.0,1.0);
    } else if (kind==4u) {
        color.a*=coverage(mask_mapping.xy+floor(local_position)*mask_mapping.zw,true);
    }
    if (kind!=0u && kind!=5u && blend==2u) color.rgb*=color.a;
    frag_color=color;
}
@end
