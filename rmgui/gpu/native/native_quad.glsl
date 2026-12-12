@vs native_quad_vs
layout(binding=0) uniform native_vertex_params { vec4 target; };
in vec2 corner;
in vec4 instance_rect;
in vec4 instance_clip;
in vec2 instance_data;
in vec4 instance_tint;
in uint instance_flags;
out vec2 device_position;
flat out vec4 shape;
flat out vec4 clip_rect;
flat out vec2 data;
flat out vec4 tint;
flat out uint flags;
vec4 stop_tuple(float rgb,float row) {
    uint bits=uint(rgb);
    return vec4(vec3(uvec3(bits,bits>>8u,bits>>16u)&uvec3(255u))/255.0,row);
}
void main() {
    flags=instance_flags;
    uint kind=flags&255u;
    vec2 lo=instance_rect.xy,hi=lo+instance_rect.zw;
    if (kind<4u) {
        lo=max(lo,instance_clip.xy);
        hi=min(hi,instance_clip.zw);
    }
    vec2 p=mix(lo,max(lo,hi),corner);
    data=instance_data;
    if (kind==4u) {
        device_position=p-instance_rect.xy;
        tint=stop_tuple(instance_clip.w,instance_clip.x);
        shape=stop_tuple(instance_data.x,instance_clip.y);
        clip_rect=stop_tuple(instance_data.y,instance_clip.z);
    } else {
        device_position=p;
        shape=instance_rect; clip_rect=instance_clip; tint=instance_tint;
    }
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
flat in vec2 data;
flat in vec4 tint;
flat in uint flags;
out vec4 frag_color;
@include_block native_cheap_coverage
@include_block native_blur_distance
vec4 cheap_stop_color(float position) {
    vec4 stop=tint;
    float a=stop.w;
    vec4 color=vec4(stop.rgb,1.0);
    if (position<=a) return color;
    float b=shape.w;
    vec4 secondColor=vec4(shape.rgb,1.0);
    if (position<b) return mix(color,secondColor,clamp((position-a)/max(b-a,0.000000001),0.0,1.0));
    if ((flags>>16u)==2u) return secondColor;
    float c=clip_rect.w;
    vec4 thirdColor=vec4(clip_rect.rgb,1.0);
    if (position<c) return mix(secondColor,thirdColor,clamp((position-b)/max(c-b,0.000000001),0.0,1.0));
    return thirdColor;
}
uint hsv_axis(uint offset,uint extent) {
    if (extent<=4292820u) return (offset*1000u+extent/2u)/extent;
    // On large clipped planes the product wraps. The unrounded quotient
    // estimate is exact or one below the rounded result; the residual
    // after subtraction fits in a uint even when the products do not.
    uint q=uint(float(offset)/float(extent)*1000.0);
    uint residual=offset*1000u+extent/2u-q*extent;
    return q+uint(residual>=extent);
}
vec4 hsv_plane(vec2 local,vec4 offset_bits,vec2 extent_bits,uint hue) {
    uvec2 offset=uvec2(floor(local))+uvec2(offset_bits.xy)+(uvec2(offset_bits.zw)<<16u);
    uint extent=uint(extent_bits.x)+(uint(extent_bits.y)<<16u);
    uint value=((1000u-hsv_axis(offset.y,extent))*255u+500u)/1000u;
    uint chroma=(value*hsv_axis(offset.x,extent)+500u)/1000u;
    uint sector=hue/600u, part=hue%600u;
    uint rise=(sector%2u==0u) ? part : 600u-part;
    uint m=value-chroma, x=m+(chroma*rise+300u)/600u;
    uvec3 rgb;
    if (sector==0u) rgb=uvec3(value,x,m);
    else if (sector==1u) rgb=uvec3(x,value,m);
    else if (sector==2u) rgb=uvec3(m,value,x);
    else if (sector==3u) rgb=uvec3(m,x,value);
    else if (sector==4u) rgb=uvec3(x,m,value);
    else rgb=uvec3(value,m,x);
    return vec4(vec3(rgb)/255.0,1.0);
}
void main() {
    uint kind=flags&255u;
    if (kind==4u) {
        frag_color=cheap_stop_color(device_position.y-0.5);
        return;
    }
    if (kind==5u) {
        vec2 position=floor(device_position)+vec2(0.5);
        float distance=blur_distance(position,clip_rect,vec4(data.x));
        bool filled=blur_frame_inside(position,clip_rect,data.x);
        float alpha=filled ? 1.0 : blur_falloff(distance,data.y);
        frag_color=vec4(0.0,0.0,0.0,alpha*tint.a);
        return;
    }
    vec2 p=device_position;
    if (kind==6u) {
        frag_color=hsv_plane(p-shape.xy,clip_rect,data,flags>>16u);
        return;
    }
    if (p.x<clip_rect.x || p.y<clip_rect.y || p.x>=clip_rect.z || p.y>=clip_rect.w) discard;
    float coverage=cheap_coverage(p-shape.xy,shape.zw,vec4(data,shape.zw),float(kind),data.x);
    frag_color=vec4(tint.rgb,tint.a*coverage);
}
@end
