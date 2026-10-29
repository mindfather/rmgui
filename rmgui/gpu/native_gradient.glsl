@vs native_field_vs
layout(binding=0) uniform native_field_vertex_params { vec4 target; };
layout(location=0) in vec2 corner;
layout(location=1) in vec4 instance_rect;
layout(location=2) in uint instance_flags;
layout(location=3) in vec4 instance_p0;
layout(location=4) in vec4 instance_p1;
layout(location=5) in uvec2 instance_indices;
layout(location=6) in vec4 instance_clip;
layout(location=7) in vec4 instance_aux;
layout(location=8) in vec4 instance_tint;
out vec2 field_position;
flat out vec4 field_p0;
flat out vec4 field_p1;
flat out uvec2 field_indices;
flat out uint field_kind;
flat out vec4 second_radial;
flat out vec4 field_aux;
flat out vec4 cheap_tint;
void main() {
    uint kind=instance_flags&255u;
    vec2 lo=instance_rect.xy,hi=instance_rect.xy+instance_rect.zw;
    if (kind>=8u) { lo=max(lo,instance_clip.xy); hi=min(hi,instance_clip.zw); }
    vec2 p=mix(lo,max(lo,hi),corner);
    field_position=p-instance_rect.xy;
    field_p0=instance_p0; field_p1=instance_p1;
    field_indices=instance_indices;
    field_kind=instance_flags&255u;
    second_radial=instance_clip;
    field_aux=instance_aux;
    cheap_tint=instance_tint;
    gl_Position=vec4(p.x/target.x*2.0-1.0,(1.0-p.y/target.y*2.0)*target.z,0.0,1.0);
}
@end

@fs native_field_fs
layout(binding=1) uniform native_field_fragment_params {
    vec4 texture_extent;
    vec4 tile0_extent;
    vec4 tile1_extent;
    vec4 atlas_extent;
};
layout(binding=0) uniform texture2D glyph_atlas;
layout(binding=1) uniform texture2D field_parameters;
layout(binding=2) uniform texture2D field_ramps;
layout(binding=3) uniform texture2D field_tile0;
layout(binding=4) uniform texture2D field_tile1;
layout(binding=0) uniform sampler glyph_sampler;
layout(binding=1) uniform sampler field_point;
layout(binding=2) uniform sampler field_linear;
in vec2 field_position;
flat in vec4 field_p0;
flat in vec4 field_p1;
flat in uvec2 field_indices;
flat in uint field_kind;
flat in vec4 second_radial;
flat in vec4 field_aux;
flat in vec4 cheap_tint;
out vec4 frag_color;
@include_block native_cheap_coverage
vec4 parameter_at(uint index) {
    return texelFetch(sampler2D(field_parameters,field_point),ivec2(int(index%256u),int(index/256u)),0);
}
vec4 stop_color(float position) {
    uint first=field_indices.x;
    int count=int(field_p1.z);
    float a=parameter_at(first).x;
    vec4 color=parameter_at(first+1u);
    if (position<a || (field_kind==0u && position<=a)) return color;
    for (int i=1;i<count;++i) {
        uint next=first+uint(i)*2u;
        float b=parameter_at(next).x;
        vec4 other=parameter_at(next+1u);
        if (position<b) return mix(color,other,clamp((position-a)/max(b-a,0.000000001),0.0,1.0));
        a=b; color=other;
    }
    return color;
}
float lattice(uvec2 p,uint seed) {
    uint h=seed^(p.x*0x27d4eb2du)^(p.y*0x165667b1u);
    h^=h>>15u; h*=0x2c1b3c6du; h^=h>>12u;
    h*=0x297a2d39u; h^=h>>15u;
    return float(h>>24u);
}
float noise_position(vec2 pixel) {
    vec2 g=(pixel+field_p0.xy)*field_p0.z;
    uvec2 cell=uvec2(floor(g))+uvec2(uint(field_p1.x)+uint(field_p1.y)*65536u,
        uint(field_p1.z)+uint(field_p0.w)*65536u);
    vec2 t=fract(g);
    vec2 smooth_value=t*t*(3.0-2.0*t);
    uint seed=field_indices.y;
    float left=mix(lattice(cell,seed),lattice(cell+uvec2(0u,1u),seed),smooth_value.y);
    float right=mix(lattice(cell+uvec2(1u,0u),seed),lattice(cell+uvec2(1u,1u),seed),smooth_value.y);
    return mix(left,right,smooth_value.x)/255.0;
}
vec4 ramp_color(float position,float row) {
    float u=(clamp(position,0.0,1.0)*(texture_extent.x-1.0)+0.5)/texture_extent.x;
    return texture(sampler2D(field_ramps,field_linear),vec2(u,(row+0.5)/texture_extent.y));
}
vec4 unorm_color(vec4 color) {
    return floor(clamp(color,vec4(0.0),vec4(1.0))*255.0+vec4(0.5))/255.0;
}
void main() {
    if (field_kind>=8u) {
        float coverage=cheap_coverage(field_position,field_p1.zw,field_aux,float(field_kind-8u),field_p0.x);
        frag_color=vec4(cheap_tint.rgb,cheap_tint.a*coverage);
        return;
    }
    float position;
    if (field_kind==0u) position=field_position.y-0.5+field_p0.x;
    else if (field_kind==1u) position=clamp(dot(field_position-field_p0.xy,field_p0.zw),0.0,1.0);
    else if (field_kind==2u) position=clamp(length((field_position-field_p0.xy)*field_p0.zw),0.0,1.0);
    else if (field_kind==3u || field_kind>=5u) position=clamp(length((field_position-vec2(0.5))*field_p0.z+field_p0.xy),0.0,1.0);
    else position=noise_position(field_position-vec2(0.5));
    vec4 color;
    if (field_p1.w>=0.0) color=ramp_color(position,field_p1.w);
    else color=stop_color(position);
    if (field_kind>=5u) {
        color=unorm_color(color);
        float other_position=length((field_position-vec2(0.5))*second_radial.z+second_radial.xy);
        vec4 other=ramp_color(other_position,field_aux.x);
        color=unorm_color(other+color*(1.0-other.a));
        if (field_kind>=6u) {
            vec2 uv=(mod(field_aux.yz+floor(field_position),tile0_extent.zw)+vec2(0.5))/tile0_extent.xy;
            if (texture_extent.z>0.0) uv.y=1.0-uv.y;
            other=textureLod(sampler2D(field_tile0,field_point),uv,0.0);
            color=unorm_color(other+color*(1.0-other.a));
        }
        if (field_kind>=7u) {
            vec2 uv=(mod(field_p1.xy+floor(field_position),tile1_extent.zw)+vec2(0.5))/tile1_extent.xy;
            if (texture_extent.w>0.0) uv.y=1.0-uv.y;
            other=textureLod(sampler2D(field_tile1,field_point),uv,0.0);
            color=unorm_color(other+color*(1.0-other.a));
        }
    }
    if (field_kind!=0u && color.a>0.0) color.rgb/=color.a;
    if (field_kind==0u) color.a=1.0;
    frag_color=color;
}
@end

@vs native_field_cached_vs
layout(binding=0) uniform native_cached_vertex_params { vec4 target; };
layout(location=0) in vec2 corner;
layout(location=1) in vec4 instance_rect;
out vec2 field_position;
void main() {
    field_position=instance_rect.zw*corner;
    vec2 p=instance_rect.xy+field_position;
    gl_Position=vec4(p.x/target.x*2.0-1.0,(1.0-p.y/target.y*2.0)*target.z,0.0,1.0);
}
@end

@fs native_field_cached_fs
layout(binding=1) uniform native_cached_fragment_params { vec4 cached_extent; };
layout(binding=0) uniform texture2D cached_field;
layout(binding=0) uniform sampler cached_point;
in vec2 field_position;
out vec4 frag_color;
void main() {
    vec2 uv=field_position/cached_extent.xy;
    if (cached_extent.z>0.0) uv.y=1.0-uv.y;
    frag_color=textureLod(sampler2D(cached_field,cached_point),uv,0.0);
}
@end
