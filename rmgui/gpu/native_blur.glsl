@block native_blur_distance
vec4 blur_geometry(vec2 p,vec4 rect,vec4 radii) {
    vec2 local=p-rect.xy,half_size=rect.zw*0.5;
    float radius=local.y<half_size.y ? (local.x<half_size.x ? radii.x : radii.y) :
        (local.x<half_size.x ? radii.w : radii.z);
    vec2 q=abs(local-half_size)-half_size+vec2(radius);
    float distance=length(max(q,vec2(0.0)))+min(max(q.x,q.y),0.0)-radius;
    return vec4(q,radius,distance);
}
float blur_distance(vec2 p,vec4 rect,vec4 radii) {
    return blur_geometry(p,rect,radii).w;
}
uvec2 blur_square(uint value) {
    uint lo=value&65535u,hi=value>>16u,cross=lo*hi,base=lo*lo;
    uint sum=base+((cross&32767u)<<17u);
    return uvec2(sum,hi*hi+(cross>>15u)+uint(sum<base));
}
bool blur_frame_inside(vec2 p,vec4 rect,float corner_radius) {
    ivec2 local=ivec2(floor(p)-rect.xy),extent=ivec2(rect.zw);
    if (any(lessThan(local,ivec2(0))) || any(greaterThanEqual(local,extent))) return false;
    int radius=int(corner_radius);
    int edge=min(local.y,extent.y-1-local.y),near_x=min(local.x,extent.x-1-local.x);
    if (edge>=radius || near_x>=radius) return true;
    // Integer row ownership: (radius-near_x)^2+(radius-edge)^2 <= radius^2.
    // Two uint words preserve the boundary without GLSL330 64-bit arithmetic.
    uvec2 x=blur_square(uint(radius-near_x)),y=blur_square(uint(radius-edge));
    uint sum=x.x+y.x;
    uvec2 squared=uvec2(sum,x.y+y.y+uint(sum<x.x)),limit=blur_square(uint(radius));
    return squared.y<limit.y || (squared.y==limit.y && squared.x<=limit.x);
}
float blur_falloff(float distance,float support) {
    if (distance<=0.0 || distance>=support) return 0.0;
    float t=distance/support;
    return (1.0-t)*(1.0-t)*(1.0+2.0*t);
}
@end

@vs native_blur_vs
layout(binding=0) uniform native_blur_vertex_params { vec4 target; };
in vec2 corner;
out vec2 task_position;
void main() {
    task_position=corner;
    gl_Position=vec4(corner.x*2.0-1.0,(1.0-corner.y*2.0)*target.z,0.0,1.0);
}
@end

@fs native_blur_fs
@include_block native_blur_distance
layout(binding=1) uniform native_blur_fragment_params {
    vec4 source_extent;
    vec4 settings;
    vec4 task_rows[9];
};
layout(binding=0) uniform texture2D blur_source;
layout(binding=0) uniform sampler blur_sampler;
in vec2 task_position;
out vec4 frag_color;
vec4 blur_fetch(vec2 pixel) {
    vec4 edge=task_rows[1];
    pixel=clamp(pixel,edge.xy+vec2(0.5),edge.xy+edge.zw-vec2(0.5));
    vec2 uv=pixel/source_extent.xy;
    if (settings.x>0.0) uv.y=1.0-uv.y;
    return textureLod(sampler2D(blur_source,blur_sampler),uv,0.0);
}
void main() {
    vec4 rect=task_rows[0],kernel=task_rows[2];
    vec2 pixel=rect.xy+task_position*rect.zw;
    if (kernel.x==0.0) {
        if (any(lessThan(pixel,vec2(0.0))) || any(greaterThanEqual(pixel,source_extent.zw))) frag_color=vec4(0.0);
        else frag_color=blur_fetch(floor(pixel)+vec2(0.5));
    } else if (kernel.x==1.0) {
        frag_color=blur_fetch(floor(pixel)+vec2(0.5));
        if (kernel.y==1.0 || (kernel.y==0.0 && settings.y>0.0)) frag_color.rgb*=frag_color.a;
    } else if (kernel.x==2.0) {
        vec2 footprint=rect.zw/settings.zw;
        vec2 offset=max(footprint-vec2(1.0),vec2(0.0))*0.5;
        frag_color=(blur_fetch(pixel+vec2(-offset.x,-offset.y))+
            blur_fetch(pixel+vec2(offset.x,-offset.y))+
            blur_fetch(pixel+vec2(-offset.x,offset.y))+
            blur_fetch(pixel+vec2(offset.x,offset.y)))*0.25;
    } else if (kernel.x==3.0) {
        float distance=blur_distance(task_position*settings.zw,task_rows[7],task_rows[8]);
        float width=max(length(vec2(dFdx(distance),dFdy(distance))),0.0001);
        frag_color=vec4(clamp(0.5-distance/width,0.0,1.0));
    } else if (kernel.x==4.0) {
        frag_color=blur_fetch(pixel)*kernel.w;
        for (int pair=0;pair<4;++pair) {
            vec2 tap=task_rows[3+pair].xy;
            vec2 offset=kernel.yz*tap.x;
            frag_color+=(blur_fetch(pixel-offset)+blur_fetch(pixel+offset))*tap.y;
        }
    } else frag_color=blur_fetch(pixel);
}
@end

@vs native_blur_surface_vs
layout(binding=0) uniform native_blur_surface_vertex_params { vec4 target; };
in vec2 corner;
in vec4 instance_rect;
in vec4 instance_clip;
in vec4 instance_uv;
in vec4 instance_tint;
in uint instance_flags;
in vec4 instance_p0;
in vec4 instance_p1;
in uvec2 instance_aux;
out vec2 device_position;
flat out vec4 destination_rect;
flat out vec4 source_rect;
flat out vec4 tint;
flat out vec4 mapping_x;
flat out vec4 mapping_y;
flat out uvec3 attributes;
void main() {
    vec2 lo=max(instance_rect.xy,instance_clip.xy);
    vec2 hi=min(instance_rect.xy+instance_rect.zw,instance_clip.zw);
    vec2 p=mix(lo,max(lo,hi),corner);
    device_position=p; destination_rect=instance_rect; source_rect=instance_uv;
    tint=instance_tint; mapping_x=instance_p0; mapping_y=instance_p1;
    attributes=uvec3(instance_flags&255u,instance_aux);
    gl_Position=vec4(p.x/target.x*2.0-1.0,(1.0-p.y/target.y*2.0)*target.z,0.0,1.0);
}
@end

@fs native_blur_surface_fs
@include_block native_blur_distance
layout(binding=1) uniform native_blur_surface_fragment_params {
    vec4 image_extent;
    vec4 mask_extent;
    vec4 settings;
};
layout(binding=0) uniform texture2D surface_image;
layout(binding=1) uniform texture2D surface_mask;
layout(binding=0) uniform sampler surface_sampler;
layout(binding=1) uniform sampler mask_sampler;
in vec2 device_position;
flat in vec4 destination_rect;
flat in vec4 source_rect;
flat in vec4 tint;
flat in vec4 mapping_x;
flat in vec4 mapping_y;
flat in uvec3 attributes;
out vec4 frag_color;
vec4 surface_fetch(vec2 pixel,bool transparent_edge) {
    if (transparent_edge && (any(lessThan(pixel,vec2(0.0))) || any(greaterThanEqual(pixel,image_extent.zw))))
        return vec4(0.0);
    vec2 uv=clamp(pixel,vec2(0.5),image_extent.zw-vec2(0.5))/image_extent.xy;
    if (settings.x>0.0) uv.y=1.0-uv.y;
    vec4 color=textureLod(sampler2D(surface_image,surface_sampler),uv,0.0);
    if (settings.z>0.0) color.rgb*=color.a;
    return color;
}
vec4 surface_bilinear(vec2 pixel,bool transparent_edge) {
    vec2 base=floor(pixel-vec2(0.5))+vec2(0.5),f=fract(pixel-vec2(0.5));
    return mix(mix(surface_fetch(base,transparent_edge),surface_fetch(base+vec2(1.0,0.0),transparent_edge),f.x),
        mix(surface_fetch(base+vec2(0.0,1.0),transparent_edge),surface_fetch(base+vec2(1.0),transparent_edge),f.x),f.y);
}
void main() {
    uint kind=attributes.x;
    bool affine=kind==1u || kind==3u;
    vec2 local=device_position-destination_rect.xy;
    vec2 pixel=source_rect.xy+local*source_rect.zw/destination_rect.zw;
    vec2 shape_point=device_position;
    if (affine) {
        shape_point=vec2(dot(mapping_x.xy,device_position)+mapping_x.z,
            dot(mapping_y.xy,device_position)+mapping_y.z);
        pixel=shape_point-source_rect.xy;
        if (any(lessThan(pixel,vec2(-0.5))) || any(greaterThan(pixel,source_rect.zw+vec2(0.5)))) discard;
    } else if (kind==2u) pixel=source_rect.xy+floor(floor(local)*source_rect.zw/destination_rect.zw)+vec2(0.5);
    vec4 color;
    if (kind==6u || kind==7u) color=vec4(1.0);
    else if (affine && settings.w<0.0) color=surface_fetch(floor(pixel)+vec2(0.5),true);
    else if (affine) color=surface_bilinear(pixel,true);
    else if (settings.z>0.0 && kind!=2u) color=surface_bilinear(pixel,false);
    else color=surface_fetch(pixel,false);
    float coverage=1.0;
    if (kind==2u) {
        float radius=min(float(attributes.y),min(mapping_x.z,mapping_x.w)*0.5);
        float distance=blur_distance(device_position,mapping_x,vec4(radius));
        float width=max(length(vec2(dFdx(distance),dFdy(distance))),0.0001);
        coverage=clamp(0.5-distance/width,0.0,1.0);
        if (abs(settings.w)>1.5) {
            vec2 mask_pixel=floor((floor(device_position)-mapping_y.xy)*mask_extent.zw/mapping_y.zw)+vec2(0.5);
            vec2 mask_uv=mask_pixel/mask_extent.xy;
            if (settings.y>0.0) mask_uv.y=1.0-mask_uv.y;
            coverage*=textureLod(sampler2D(surface_mask,mask_sampler),mask_uv,0.0).r;
        }
    } else if (kind==3u) {
        float distance=blur_distance(shape_point,vec4(0.0,0.0,vec2(attributes.yz)),vec4(mapping_y.w));
        if (distance<=0.0) discard;
    } else if (kind==4u || kind==5u || kind==6u || kind==7u) {
        vec4 geometry=blur_geometry(device_position,mapping_x,mapping_y);
        bool frame=kind==5u || kind==7u;
        bool filled=frame && blur_frame_inside(device_position,mapping_x,mapping_y.x);
        if (filled) color=vec4(1.0);
        else if (geometry.w<=0.0) color=vec4(0.0);
        else {
            float support=float(attributes.y);
            bool curved=geometry.z<2.0*support && geometry.x>-2.0*support && geometry.y>-2.0*support;
            float alpha=kind>=6u || curved ? blur_falloff(geometry.w,support) : min(color.a*2.0,1.0);
            color=vec4(alpha);
        }
    }
    float opacity=affine ? mapping_x.w : 1.0;
    frag_color=vec4(color.rgb*tint.rgb*tint.a,color.a*tint.a)*(coverage*opacity);
}
@end
