@block native_image_vs_inputs
layout(binding=0) uniform native_image_vertex_params { vec4 target; };
layout(binding=3) uniform texture2D paint_parameters;
layout(binding=3) uniform sampler parameter_sampler;
in vec2 corner;
in vec4 instance_rect;
in vec4 instance_clip;
in uvec2 instance_data;
in vec4 instance_tint;
in uint instance_flags;
out vec2 device_position;
flat out vec4 shape;
flat out vec4 source_rect;
flat out vec4 tint;
flat out vec4 control;
flat out vec4 rounded;
flat out vec4 mask_rect;
flat out vec4 borders;
flat out vec4 destination_borders;
flat out vec4 tile;
flat out vec4 options;
flat out vec4 shade_low;
flat out vec4 shade_middle;
flat out vec4 shade_high;
vec4 parameter_at(float index) {
    return texelFetch(sampler2D(paint_parameters,parameter_sampler),ivec2(mod(index,target.w),floor(index/target.w)),0);
}
vec4 parameter(float row) {
    return parameter_at(float(instance_flags&0x0fffffffu)+row);
}
@end

@block native_image_vs_body
    vec2 lo=max(instance_rect.xy,instance_clip.xy);
    vec2 hi=min(instance_rect.xy+instance_rect.zw,instance_clip.zw);
    vec2 p=mix(lo,max(lo,hi),corner);
    device_position=p; shape=instance_rect;
    tint=instance_tint;
    vec2 data=uintBitsToFloat(instance_data);
    source_rect=vec4(data,shape.zw);
    control=vec4(-float((instance_flags&255u)+1u),data.x,0.0,0.0);
    rounded=vec4(0.0); mask_rect=vec4(0.0);
    borders=vec4(0.0); destination_borders=vec4(0.0);
    tile=vec4(0.0); options=vec4(0.0);
    shade_low=vec4(0.0); shade_middle=vec4(0.0); shade_high=vec4(0.0);
    if ((instance_flags&0x80000000u)!=0u) {
        source_rect=(instance_flags&0x10000000u)!=0u ? parameter_at(float(instance_data.x)) :
            vec4(instance_data&65535u,instance_data>>16u);
        control=parameter(0.0);
        if (control.y>0.0) rounded=parameter(1.0);
        if (control.z>0.0) mask_rect=parameter(2.0);
        if (control.x>=3.0) options=parameter(6.0);
        if (control.x==3.0) {
            borders=parameter(3.0); destination_borders=parameter(4.0);
        } else if (control.x==4.0) tile=parameter(5.0);
        if (options.w>0.0) {
            shade_low=parameter(7.0); shade_middle=parameter(8.0); shade_high=parameter(9.0);
        }
    }
    gl_Position=vec4(p.x/target.x*2.0-1.0,(1.0-p.y/target.y*2.0)*target.z,0.0,1.0);
@end

@vs native_image_vs
@include_block native_image_vs_inputs
void main() {
@include_block native_image_vs_body
}
@end

@vs native_image_multi_vs
@include_block native_image_vs_inputs
flat out uint source_slot;
void main() {
@include_block native_image_vs_body
    source_slot=(instance_flags>>29u)&3u;
}
@end

@block native_image_fragment
layout(binding=0) uniform texture2D glyph_atlas;
layout(binding=0) uniform sampler glyph_sampler;
layout(binding=2) uniform texture2D shape_image;
layout(binding=1) uniform sampler source_sampler;
layout(binding=2) uniform sampler shape_sampler;
in vec2 device_position;
flat in vec4 shape;
flat in vec4 source_rect;
flat in vec4 tint;
flat in vec4 control;
flat in vec4 rounded;
flat in vec4 mask_rect;
flat in vec4 borders;
flat in vec4 destination_borders;
flat in vec4 tile;
flat in vec4 options;
flat in vec4 shade_low;
flat in vec4 shade_middle;
flat in vec4 shade_high;
out vec4 frag_color;
@end

@block native_image_single
layout(binding=1) uniform native_image_fragment_params {
    vec4 image_extent;
    vec4 mask_extent;
    vec4 settings;
    vec4 atlas_extent;
};
layout(binding=1) uniform texture2D source_image;
void select_source() {}
vec4 sample_source(vec2 uv) { return textureLod(sampler2D(source_image,source_sampler),uv,0.0); }
@end

// Sources of one run may differ in extent, orientation and representation:
// each has its own row, and settings is assembled per instance in the
// single-source layout (x parameter width, y representation, z source
// orientation, w mask orientation).
@block native_image_multi
layout(binding=1) uniform native_image_multi_fragment_params {
    vec4 mask_extent;
    vec4 shared_settings;
    vec4 atlas_extent;
    vec4 source_extents[4];
    vec4 source_settings[4];
};
layout(binding=1) uniform texture2D source_image;
layout(binding=5) uniform texture2D source_image1;
layout(binding=6) uniform texture2D source_image2;
layout(binding=7) uniform texture2D source_image3;
flat in uint source_slot;
vec4 image_extent;
vec4 settings;
void select_source() {
    int index=int(min(source_slot,3u));
    image_extent=source_extents[index];
    settings=vec4(shared_settings.x,source_settings[index].y,source_settings[index].z,shared_settings.w);
}
vec4 sample_source(vec2 uv) {
    switch (source_slot) {
    case 1u: return textureLod(sampler2D(source_image1,source_sampler),uv,0.0);
    case 2u: return textureLod(sampler2D(source_image2,source_sampler),uv,0.0);
    case 3u: return textureLod(sampler2D(source_image3,source_sampler),uv,0.0);
    default: return textureLod(sampler2D(source_image,source_sampler),uv,0.0);
    }
}
@end

@block native_image_straight_single
layout(binding=4) uniform texture2D straight_image;
layout(binding=4) uniform sampler straight_sampler;
vec4 sample_straight(vec2 uv) { return textureLod(sampler2D(straight_image,straight_sampler),uv,0.0); }
@end

@block native_image_straight_multi
layout(binding=4) uniform texture2D straight_image;
layout(binding=8) uniform texture2D straight_image1;
layout(binding=9) uniform texture2D straight_image2;
layout(binding=10) uniform texture2D straight_image3;
layout(binding=4) uniform sampler straight_sampler;
vec4 sample_straight(vec2 uv) {
    switch (source_slot) {
    case 1u: return textureLod(sampler2D(straight_image1,straight_sampler),uv,0.0);
    case 2u: return textureLod(sampler2D(straight_image2,straight_sampler),uv,0.0);
    case 3u: return textureLod(sampler2D(straight_image3,straight_sampler),uv,0.0);
    default: return textureLod(sampler2D(straight_image,straight_sampler),uv,0.0);
    }
}
@end

@block native_image_cheap
    if (control.x<0.0) {
        float coverage=cheap_coverage(device_position-shape.xy,shape.zw,source_rect,
            -control.x-1.0,control.y);
        frag_color=vec4(tint.rgb,tint.a*coverage);
        return;
    }
@end

@block native_image_coverage
    float coverage=1.0;
    if (control.y>0.0) {
        vec2 q=abs(device_position-rounded.xy-rounded.zw*0.5)-(rounded.zw*0.5-vec2(control.y));
        float distance=length(max(q,vec2(0.0)))+min(max(q.x,q.y),0.0)-control.y;
        coverage=clamp(0.5-distance,0.0,1.0);
    }
    if (control.z>0.0) {
        vec2 uv=(floor((floor(device_position)-mask_rect.xy)/mask_rect.zw*mask_extent.zw)+vec2(0.5))/mask_extent.xy;
        if (settings.w>0.0) uv.y=1.0-uv.y;
        coverage*=texture(sampler2D(shape_image,shape_sampler),uv).r;
    }
    frag_color=vec4(color.rgb,color.a*coverage);
@end

@block native_image_nearest_body
/* Quotients below are of integer-valued operands; float division and mod() are
 * not correctly rounded on every GPU (radeonsi), which moves a texel whenever
 * the exact quotient is a whole number. Integer division is exact, and the
 * operands are kept non-negative because % is undefined for negatives. */
float scaled(float i,float numerator,float denominator) {
    return float((int(i)*int(numerator))/max(int(denominator),1));
}
float wrapped(float i,float period) {
    int p=max(int(period),1),v=int(i);
    if (v<0) v+=((-v)/p+1)*p;
    return float(v%p);
}
float stretch(float i,float source_count,float destination_count) {
    if (destination_count<=1.0) return 0.0;
    return floor(i*(source_count-1.0)/(destination_count-1.0)+0.5);
}
vec3 sprite_cell(float i,float destination_count,float source_count,float near_source,float far_source,float near_dest,float far_dest) {
    if (i<near_dest) return vec3(i,near_source,near_dest);
    if (i>=destination_count-far_dest) return vec3(i-destination_count+far_dest,far_source,far_dest);
    return vec3(i-near_dest,source_count-near_source-far_source,destination_count-near_dest-far_dest);
}
void main() {
@include_block native_image_cheap
    select_source();
    vec2 local=floor(device_position-shape.xy);
    vec2 pixel=source_rect.xy;
    if (control.x==3.0) {
        vec3 x=sprite_cell(local.x,shape.z,source_rect.z,borders.x,borders.z,destination_borders.x,destination_borders.z);
        vec3 y=sprite_cell(local.y,shape.w,source_rect.w,borders.y,borders.w,destination_borders.y,destination_borders.w);
        bool center_x=local.x>=destination_borders.x && local.x<shape.z-destination_borders.z;
        bool center_y=local.y>=destination_borders.y && local.y<shape.w-destination_borders.w;
        if (x.y<=0.0 || y.y<=0.0 || (center_x && center_y && options.z>0.0)) discard;
        bool tiled=center_x && center_y ? options.y>=2.0 : mod(options.y,2.0)>0.0;
        vec2 period=max(vec2(1.0),floor(vec2(x.y,y.y)*options.x/100.0+vec2(0.5)));
        float sx=center_x && tiled ? scaled(wrapped(x.x,period.x),x.y,period.x) : stretch(x.x,x.y,x.z);
        float sy=center_y && tiled ? scaled(wrapped(y.x,period.y),y.y,period.y) : stretch(y.x,y.y,y.z);
        if (local.x>=destination_borders.x) sx+=center_x ? borders.x : source_rect.z-borders.z;
        if (local.y>=destination_borders.y) sy+=center_y ? borders.y : source_rect.w-borders.w;
        pixel+=vec2(sx,sy)+vec2(0.5);
    } else if (control.x==4.0) {
        pixel+=vec2(scaled(wrapped(floor(device_position.x)-tile.x,tile.z),source_rect.z,tile.z),
            scaled(wrapped(floor(device_position.y)-tile.y,tile.w),source_rect.w,tile.w))+vec2(0.5);
    } else if (control.x==1.0) {
        pixel+=vec2(stretch(local.x,source_rect.z,shape.z),stretch(local.y,source_rect.w,shape.w))+vec2(0.5);
    } else pixel+=vec2(scaled(local.x,source_rect.z,shape.z),scaled(local.y,source_rect.w,shape.w))+vec2(0.5);
    vec4 color;
    vec2 uv=clamp(pixel,source_rect.xy+vec2(0.5),source_rect.xy+source_rect.zw-vec2(0.5))/image_extent.xy;
    if (settings.z>0.0) uv.y=1.0-uv.y;
    color=sample_source(uv);
    if (settings.y>0.0) color.rgb=color.a>0.0 ? color.rgb/color.a : vec3(0.0);
    float stops=options.w;
    if (stops>0.0) {
        float luminance=dot(color.rgb,vec3(54.0,183.0,19.0))/256.0;
        vec4 ramp;
        if (stops==2.0) ramp=mix(shade_low,shade_high,luminance);
        else if (luminance<=128.0/255.0) ramp=mix(shade_low,shade_middle,luminance*255.0/128.0);
        else ramp=mix(shade_middle,shade_high,(luminance*255.0-128.0)/127.0);
        color=vec4(ramp.rgb,color.a*ramp.a);
    } else color*=tint;
@include_block native_image_coverage
}
@end

@block native_image_filtered_body
vec4 fetch_source(vec2 pixel) {
    vec2 uv=pixel/image_extent.xy;
    if (settings.z>0.0) uv.y=1.0-uv.y;
    return sample_source(uv);
}
vec4 straight_bilinear(vec2 pixel) {
    vec2 base=floor(pixel-vec2(0.5));
    vec2 weight=fract(pixel-vec2(0.5));
    vec2 lo=source_rect.xy+vec2(0.5),hi=source_rect.xy+source_rect.zw-vec2(0.5);
    vec4 a=fetch_source(clamp(base+vec2(0.5,0.5),lo,hi)); a.rgb*=a.a;
    vec4 b=fetch_source(clamp(base+vec2(1.5,0.5),lo,hi)); b.rgb*=b.a;
    vec4 c=fetch_source(clamp(base+vec2(0.5,1.5),lo,hi)); c.rgb*=c.a;
    vec4 d=fetch_source(clamp(base+vec2(1.5,1.5),lo,hi)); d.rgb*=d.a;
    return mix(mix(a,b,weight.x),mix(c,d,weight.x),weight.y);
}
vec4 filter_axis(float center,float extent,out int pairs) {
    if (extent<=2.0) {
        pairs=1;
        return vec4(center,0.0,0.0,extent);
    }
    float lo=center-extent*0.5,hi=center+extent*0.5;
    float first=floor(lo);
    pairs=(int(ceil(hi)-first)+1)/2;
    return vec4(lo,hi,first,extent);
}
vec2 filter_pair(vec4 axis,int pair_index) {
    if (axis.w<=2.0) return vec2(axis.x,1.0);
    float first=axis.z+float(pair_index)*2.0;
    float a=max(0.0,min(axis.y,first+1.0)-max(axis.x,first));
    float b=max(0.0,min(axis.y,first+2.0)-max(axis.x,first+1.0));
    float sum=a+b;
    return vec2(first+0.5+(sum>0.0 ? b/sum : 0.0),sum/axis.w);
}
vec4 filtered_source(vec2 pixel) {
    vec2 ratio=source_rect.zw/shape.zw;
    vec2 lo=source_rect.xy+vec2(0.5),hi=source_rect.xy+source_rect.zw-vec2(0.5);
    if (all(lessThanEqual(ratio,vec2(2.0)))) return fetch_source(clamp(pixel,lo,hi));
    int columns,rows;
    vec4 horizontal=filter_axis(pixel.x,ratio.x,columns);
    vec4 vertical=filter_axis(pixel.y,ratio.y,rows);
    vec4 result=vec4(0.0);
    for (int y=0;y<rows;++y) {
        vec2 py=filter_pair(vertical,y);
        for (int x=0;x<columns;++x) {
            vec2 px=filter_pair(horizontal,x);
            if (px.y*py.y>0.0)
                result+=fetch_source(clamp(vec2(px.x,py.x),lo,hi))*(px.y*py.y);
        }
    }
    return result;
}
void main() {
@include_block native_image_cheap
    select_source();
    /* The rasterized pixel's center, not the interpolated varying: its error
     * depends on the quad's clipped corners, so the same blit clipped to a
     * damage region would shift the bilinear weights by a unit on radeonsi. */
    vec2 pixel=source_rect.xy;
    pixel+=(floor(device_position)+vec2(0.5)-shape.xy)*source_rect.zw/shape.zw;
    vec4 color;
    if (settings.y==0.0) color=straight_bilinear(pixel);
    else color=filtered_source(pixel);
    color.rgb=color.a>0.0 ? color.rgb/color.a : vec3(0.0);
    vec2 point=clamp(pixel,source_rect.xy+vec2(0.5),source_rect.xy+source_rect.zw-vec2(0.5));
    if (color.a==0.0 && all(lessThanEqual(source_rect.zw/shape.zw,vec2(2.0))) &&
        all(lessThan(abs(fract(point-vec2(0.5))),vec2(0.00001)))) {
        vec2 uv=point/image_extent.xy;
        if (settings.z>0.0) uv.y=1.0-uv.y;
        color.rgb=sample_straight(uv).rgb;
    }
    color.a=floor(color.a*255.0+0.5001)/255.0;
    color*=tint;
@include_block native_image_coverage
}
@end

@fs native_image_nearest_fs
@include_block native_image_fragment
@include_block native_image_single
@include_block native_cheap_coverage
@include_block native_image_nearest_body
@end

@fs native_image_filtered_fs
@include_block native_image_fragment
@include_block native_image_single
@include_block native_image_straight_single
@include_block native_cheap_coverage
@include_block native_image_filtered_body
@end

@fs native_image_nearest_multi_fs
@include_block native_image_fragment
@include_block native_image_multi
@include_block native_cheap_coverage
@include_block native_image_nearest_body
@end

@fs native_image_filtered_multi_fs
@include_block native_image_fragment
@include_block native_image_multi
@include_block native_image_straight_multi
@include_block native_cheap_coverage
@include_block native_image_filtered_body
@end
