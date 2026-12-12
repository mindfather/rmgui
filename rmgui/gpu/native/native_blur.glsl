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
bool blur_frame_inside(vec2 p,vec4 rect,float corner_radius) {
    vec2 local=floor(p)-rect.xy;
    if (any(lessThan(local,vec2(0.0))) || any(greaterThanEqual(local,rect.zw))) return false;
    float edge=min(local.y,rect.w-1.0-local.y),near_x=min(local.x,rect.z-1.0-local.x);
    if (edge>=corner_radius || near_x>=corner_radius) return true;
    // Preflight limits radius to 2048, so these integer-valued float products
    // and their sum are exact within the float24 significand.
    vec2 delta=vec2(corner_radius-near_x,corner_radius-edge);
    return dot(delta,delta)<=corner_radius*corner_radius;
}
float blur_falloff(float distance,float support) {
    if (distance<=0.0 || distance>=support) return 0.0;
    float t=distance/support;
    return (1.0-t)*(1.0-t)*(1.0+2.0*t);
}
float blur_shadow_alpha(float distance,float blur) {
    float x=floor(floor(distance*256.0)*128.0/blur)/65536.0;
    float ax=abs(x),cover;
    if (ax>=1.5) cover=0.0;
    else if (ax>=0.5) {
        float t=1.5-ax;
        cover=t*t*t/6.0;
    } else cover=0.5-0.75*ax+ax*ax*ax/3.0;
    return floor(clamp(x<0.0 ? 1.0-cover : cover,0.0,1.0)*255.0+0.5)/255.0;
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

@block native_blur_sampling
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
@end

// The host dispatches zero to three pairs here. Keep the general task
// program free of variable bounds and branches on the Gaussian tap count.
@fs native_blur_short_fs
@include_block native_blur_sampling
void main() {
    vec4 rect=task_rows[0],kernel=task_rows[2];
    vec2 pixel=rect.xy+(floor(task_position*settings.zw)+vec2(0.5))*rect.zw/settings.zw;
    frag_color=blur_fetch(pixel)*kernel.w;
    int pairs=int(task_rows[3].z);
    for (int pair=0;pair<3;++pair) {
        if (pair>=pairs) break;
        vec2 tap=task_rows[3+pair].xy;
        vec2 offset=kernel.yz*tap.x;
        frag_color+=(blur_fetch(pixel-offset)+blur_fetch(pixel+offset))*tap.y;
    }
}
@end

@fs native_blur_fs
@include_block native_blur_distance
@include_block native_blur_sampling
vec4 blur_texel(ivec2 pixel) {
    if (settings.x>0.0) pixel.y=int(source_extent.y)-1-pixel.y;
    return texelFetch(sampler2D(blur_source,blur_sampler),pixel,0);
}
void main() {
    vec4 rect=task_rows[0],kernel=task_rows[2];
    vec2 pixel=rect.xy+(floor(task_position*settings.zw)+vec2(0.5))*rect.zw/settings.zw;
    if (kernel.x==0.0) {
        if (any(lessThan(pixel,vec2(0.0))) || any(greaterThanEqual(pixel,source_extent.zw))) frag_color=vec4(0.0);
        else frag_color=blur_fetch(floor(pixel)+vec2(0.5));
    } else if (kernel.x==1.0) {
        frag_color=blur_fetch(floor(pixel)+vec2(0.5));
        if (kernel.y==1.0 || (kernel.y==0.0 && settings.y>0.0)) frag_color.rgb*=frag_color.a;
    } else if (kernel.x==2.0) {
        vec2 footprint=rect.zw/settings.zw;
        vec2 offset=max(footprint-vec2(1.0),vec2(0.0))*0.75;
        frag_color=(blur_fetch(pixel+vec2(-offset.x,-offset.y))+
            blur_fetch(pixel+vec2(offset.x,-offset.y))+
            blur_fetch(pixel+vec2(-offset.x,offset.y))+
            blur_fetch(pixel+vec2(offset.x,offset.y)))*0.25;
    } else if (kernel.x==3.0) {
        vec4 shape=task_rows[7];
        float radius=task_rows[8].x;
        bool inside=(kernel.y==0.0 || kernel.z>0.0) && blur_frame_inside(pixel,shape,radius);
        float alpha=kernel.y>0.0 ? blur_shadow_alpha(blur_distance(pixel,shape,vec4(radius)),kernel.y) :
            (inside ? 1.0 : 0.0);
        frag_color=vec4(kernel.z>0.0 && inside ? 0.0 : alpha);
    } else if (kernel.x==4.0) {
        frag_color=blur_fetch(pixel)*kernel.w;
        for (int pair=0;pair<4;++pair) {
            vec2 tap=task_rows[3+pair].xy;
            vec2 offset=kernel.yz*tap.x;
            frag_color+=(blur_fetch(pixel-offset)+blur_fetch(pixel+offset))*tap.y;
        }
    } else if (kernel.x==5.0) {
        bool vertical=kernel.y>0.0;
        ivec2 destination=ivec2(floor(task_position*settings.zw));
        int extent=int(vertical ? rect.w : rect.z);
        int count=int(vertical ? settings.w : settings.z);
        int index=vertical ? destination.y : destination.x;
        int first=int(float(index)*float(extent)/float(count));
        // The quotient estimate is within two integers for extents <= 2^23.
        // Low-word products preserve the exact residual in (-2*count,3*count).
        int remainder=int(uint(index)*uint(extent)-uint(first)*uint(count));
        for (int correction=0;correction<2;++correction) {
            if (remainder<0) { --first; remainder+=count; }
            else if (remainder>=count) { ++first; remainder-=count; }
        }
        ivec2 texel=ivec2(rect.xy)+(vertical ?
            ivec2(destination.x,first) : ivec2(first,destination.y));
        int remaining=extent;
        vec4 sum=vec4(0.0);
        for (int tap=0;tap<extent && remaining>0;++tap) {
            int weight=min(count-remainder,remaining);
            vec4 sample_color=blur_texel(texel);
            if (kernel.z==1.0) sample_color.rgb*=sample_color.a;
            sum+=sample_color*float(weight);
            remaining-=weight;
            remainder=0;
            texel+=vertical ? ivec2(0,1) : ivec2(1,0);
        }
        frag_color=sum/float(extent);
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

@block native_blur_surface_inputs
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
// Which of the run's sources this instance samples: layer and shadow
// composites store the index in the instance's first auxiliary word.
uint source_index;
@end

@block native_blur_surface_body
vec4 surface_fetch(vec2 pixel,bool transparent_edge) {
    if (transparent_edge && (any(lessThan(pixel,vec2(0.0))) || any(greaterThanEqual(pixel,source_rect.zw))))
        return vec4(0.0);
    vec2 uv=clamp(pixel,vec2(0.5),image_extent.zw-vec2(0.5))/image_extent.xy;
    if (settings.x>0.0) uv.y=1.0-uv.y;
    vec4 color=source_lod(uv);
    if (settings.z>0.0) color.rgb*=color.a;
    return color;
}
// For texel centres only: the clamped centre floors to the texel the
// normalised fetch selects, without the divide, flip arithmetic or filter.
vec4 surface_texel(vec2 center,bool transparent_edge) {
    if (transparent_edge && (any(lessThan(center,vec2(0.0))) || any(greaterThanEqual(center,source_rect.zw))))
        return vec4(0.0);
    ivec2 texel=ivec2(clamp(center,vec2(0.5),image_extent.zw-vec2(0.5)));
    if (settings.x>0.0) texel.y=int(image_extent.y)-1-texel.y;
    vec4 color=source_load(texel);
    if (settings.z>0.0) color.rgb*=color.a;
    return color;
}
vec4 surface_bilinear(vec2 pixel,bool transparent_edge) {
    vec2 base=floor(pixel-vec2(0.5))+vec2(0.5),f=fract(pixel-vec2(0.5));
    // Interior: all four taps are inside both the source rect and the image,
    // so no tap is clamped or transparent and the filter result is the same
    // weighted sum of premultiplied texels. One filtered fetch replaces four
    // texel fetches (the sampler quantises the weights to 1/256).
    vec2 limit=min(source_rect.zw,image_extent.zw)-vec2(1.5);
    if (transparent_edge && settings.z==0.0 && all(greaterThanEqual(base,vec2(0.5))) &&
        all(lessThanEqual(base,limit))) {
        vec2 uv=(base+f)/image_extent.xy;
        if (settings.x>0.0) uv.y=1.0-uv.y;
        return source_lod(uv);
    }
    return mix(mix(surface_texel(base,transparent_edge),surface_texel(base+vec2(1.0,0.0),transparent_edge),f.x),
        mix(surface_texel(base+vec2(0.0,1.0),transparent_edge),surface_texel(base+vec2(1.0),transparent_edge),f.x),f.y);
}
void main() {
    uint kind=attributes.x;
    bool affine=kind==1u || kind==3u;
    source_index=affine ? attributes.y : 0u;
    select_source();
    vec2 position=floor(device_position)+vec2(0.5);
    vec2 local=position-destination_rect.xy;
    vec2 pixel=source_rect.xy+local*source_rect.zw/destination_rect.zw;
    vec2 shape_point=position;
    if (affine) {
        vec2 offset=floor(local);
        shape_point=vec2(dot(mapping_x.xy,offset)+mapping_x.z,
            dot(mapping_y.xy,offset)+mapping_y.z);
        pixel=shape_point-source_rect.xy;
        if (any(lessThan(pixel,vec2(-0.5))) || any(greaterThan(pixel,source_rect.zw+vec2(0.5)))) discard;
        if (mapping_y.w>0.0 && kind==1u) {
            // A constant child still has transparent texels beyond its edges.
            // Use the affine lattice, not the device-space quad boundary.
            vec4 solid=vec4(tint.rgb,1.0);
            if (settings.w<0.0) {
                if (any(lessThan(pixel,vec2(0.0))) || any(greaterThanEqual(pixel,source_rect.zw))) discard;
            } else {
                if (any(greaterThanEqual(pixel,source_rect.zw+vec2(0.5)))) discard;
                vec2 base=floor(pixel-vec2(0.5)),f=fract(pixel-vec2(0.5));
                if (base.x<0.0) solid=mix(vec4(0.0),solid,f.x);
                else if (base.x+1.0>=source_rect.z) solid=mix(solid,vec4(0.0),f.x);
                if (base.y<0.0) solid=mix(vec4(0.0),solid,f.y);
                else if (base.y+1.0>=source_rect.w) solid=mix(solid,vec4(0.0),f.y);
            }
            frag_color=solid*tint.a;
            return;
        }
    } else if (kind==2u) pixel=source_rect.xy+floor(floor(local)*source_rect.zw/destination_rect.zw)+vec2(0.5);
    vec4 color;
    if (kind==4u || kind==5u) color=vec4(1.0);
    else if (affine && settings.w<0.0) color=surface_texel(floor(pixel)+vec2(0.5),true);
    else if (affine) color=surface_bilinear(pixel,true);
    else if (settings.z>0.0 && kind!=2u) color=surface_bilinear(pixel,false);
    else color=surface_fetch(pixel,false);
    float coverage=1.0;
    if (kind==2u) {
        float radius=min(float(attributes.y),min(mapping_x.z,mapping_x.w)*0.5);
        if (radius>0.0) {
            float distance=blur_distance(position,mapping_x,vec4(radius));
            float width=max(length(vec2(dFdx(distance),dFdy(distance))),0.0001);
            coverage=clamp(0.5-distance/width,0.0,1.0);
        }
        if (abs(settings.w)>1.5) {
            vec2 mask_pixel=floor((floor(position)-mapping_y.xy)*mask_extent.zw/mapping_y.zw)+vec2(0.5);
            vec2 mask_uv=mask_pixel/mask_extent.xy;
            if (settings.y>0.0) mask_uv.y=1.0-mask_uv.y;
            coverage*=textureLod(sampler2D(surface_mask,mask_sampler),mask_uv,0.0).r;
        }
    } else if (kind==4u || kind==5u) {
        float distance=blur_distance(position,mapping_x,mapping_y);
        bool filled=kind==5u && blur_frame_inside(position,mapping_x,mapping_y.x);
        color=vec4(filled ? 1.0 : blur_falloff(distance,float(attributes.y)));
    }
    float opacity=affine ? mapping_x.w : 1.0;
    if (kind==3u) {
        float alpha=floor(color.a*255.0+0.5)/255.0;
        alpha=floor(alpha*tint.a*255.0+0.5)/255.0;
        alpha=floor(alpha*opacity*255.0+0.5)/255.0;
        frag_color=vec4(tint.rgb*alpha,alpha);
    } else frag_color=vec4(color.rgb*tint.rgb*tint.a,color.a*tint.a)*(coverage*opacity);
}
@end

@fs native_blur_surface_fs
@include_block native_blur_distance
@include_block native_blur_surface_inputs
layout(binding=1) uniform native_blur_surface_fragment_params {
    vec4 image_extent;
    vec4 mask_extent;
    vec4 settings;
};
layout(binding=0) uniform texture2D surface_image;
layout(binding=1) uniform texture2D surface_mask;
void select_source() {}
vec4 source_lod(vec2 uv) { return textureLod(sampler2D(surface_image,surface_sampler),uv,0.0); }
vec4 source_load(ivec2 texel) { return texelFetch(sampler2D(surface_image,surface_sampler),texel,0); }
@include_block native_blur_surface_body
@end

@fs native_blur_surface_multi_fs
@include_block native_blur_distance
@include_block native_blur_surface_inputs
// Sources of one run may differ in extent, orientation and alpha
// representation: each has its own row; mask and sampling settings are
// shared. settings is assembled per instance in the single-source layout.
layout(binding=1) uniform native_blur_surface_multi_fragment_params {
    vec4 mask_extent;
    vec4 shared_settings;
    vec4 source_extents[8];
    vec4 source_settings[8];
};
layout(binding=0) uniform texture2D surface_image;
layout(binding=1) uniform texture2D surface_mask;
layout(binding=2) uniform texture2D surface_image1;
layout(binding=3) uniform texture2D surface_image2;
layout(binding=4) uniform texture2D surface_image3;
layout(binding=5) uniform texture2D surface_image4;
layout(binding=6) uniform texture2D surface_image5;
layout(binding=7) uniform texture2D surface_image6;
layout(binding=8) uniform texture2D surface_image7;
vec4 image_extent;
vec4 settings;
void select_source() {
    int index=int(min(source_index,7u));
    image_extent=source_extents[index];
    settings=vec4(source_settings[index].x,shared_settings.y,source_settings[index].z,shared_settings.w);
}
vec4 source_lod(vec2 uv) {
    switch (source_index) {
    case 1u: return textureLod(sampler2D(surface_image1,surface_sampler),uv,0.0);
    case 2u: return textureLod(sampler2D(surface_image2,surface_sampler),uv,0.0);
    case 3u: return textureLod(sampler2D(surface_image3,surface_sampler),uv,0.0);
    case 4u: return textureLod(sampler2D(surface_image4,surface_sampler),uv,0.0);
    case 5u: return textureLod(sampler2D(surface_image5,surface_sampler),uv,0.0);
    case 6u: return textureLod(sampler2D(surface_image6,surface_sampler),uv,0.0);
    case 7u: return textureLod(sampler2D(surface_image7,surface_sampler),uv,0.0);
    default: return textureLod(sampler2D(surface_image,surface_sampler),uv,0.0);
    }
}
vec4 source_load(ivec2 texel) {
    switch (source_index) {
    case 1u: return texelFetch(sampler2D(surface_image1,surface_sampler),texel,0);
    case 2u: return texelFetch(sampler2D(surface_image2,surface_sampler),texel,0);
    case 3u: return texelFetch(sampler2D(surface_image3,surface_sampler),texel,0);
    case 4u: return texelFetch(sampler2D(surface_image4,surface_sampler),texel,0);
    case 5u: return texelFetch(sampler2D(surface_image5,surface_sampler),texel,0);
    case 6u: return texelFetch(sampler2D(surface_image6,surface_sampler),texel,0);
    case 7u: return texelFetch(sampler2D(surface_image7,surface_sampler),texel,0);
    default: return texelFetch(sampler2D(surface_image,surface_sampler),texel,0);
    }
}
@include_block native_blur_surface_body
@end
