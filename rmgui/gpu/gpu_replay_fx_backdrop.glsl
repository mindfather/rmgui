@vs backdrop_vs
layout(location=0) in vec2 corner;
layout(location=1) in vec4 instance_bounds;
layout(location=2) in vec4 instance_color;
layout(location=3) in vec4 instance_line;
layout(location=4) in vec4 instance_shape;
layout(binding=0) uniform backdrop_geometry {
    vec4 bounds;
    vec4 viewport;
};
out vec2 pixel;
flat out ivec4 particle_color;
flat out ivec4 particle_line;
flat out int particle_streak;
void main() {
    vec4 box=viewport.w!=0.0?instance_bounds:bounds;
    pixel = box.xy + corner * box.zw;
    particle_color=ivec4(instance_color);
    particle_line=ivec4(instance_line);
    particle_streak=int(instance_shape.x);
    gl_Position = vec4(pixel.x * 2.0 / viewport.x - 1.0,
        (1.0 - pixel.y * 2.0 / viewport.y) * viewport.z, 0.0, 1.0);
}
@end

@fs backdrop_fs
layout(binding=1) uniform backdrop_effect {
    ivec4 rect;
    ivec4 control;
    ivec4 argument0;
    ivec4 argument1;
    ivec4 source_size;
    ivec4 light;
    ivec4 palette[64];
};
layout(binding=0) uniform texture2D source_image;
layout(binding=1) uniform texture2D mask_image;
layout(binding=0) uniform sampler point_sampler;
in vec2 pixel;
flat in ivec4 particle_color;
flat in ivec4 particle_line;
flat in int particle_streak;
out vec4 frag_color;
uint div255(uint n) { n += 128u; return (n + (n >> 8u)) >> 8u; }
layout(binding=2) uniform texture2D destination_image;
uvec4 scale255(uvec4 c, uint a) {
    return uvec4(div255(c.r*a), div255(c.g*a), div255(c.b*a), div255(c.a*a));
}
int floor_div(int a, int b) { return a>=0?a/b:-((-a+b-1)/b); }
/* Positive source extents and bounded coordinates exclude INT_MIN. */
int floor_mod(int a, int b) {
    uint magnitude=uint(a<0 ? -a : a);
    uint remainder=magnitude%uint(b);
    return a<0 && remainder!=0u ? b-int(remainder) : int(remainder);
}
uint lattice(ivec2 p) {
    uint h = uint(argument0.x) ^ (uint(p.x)*0x27d4eb2du) ^ (uint(p.y)*0x165667b1u);
    h ^= h >> 15u; h *= 0x2c1b3c6du; h ^= h >> 12u;
    h *= 0x297a2d39u; h ^= h >> 15u;
    return h >> 24u;
}
uint smooth_weight(int f, int shift) {
    uint t = uint(f) << uint(8-shift);
    return (t*t*(768u-2u*t)) >> 16u;
}
int noise_index(ivec2 p) {
    int cell = 1 << argument0.y;
    ivec2 g = p + argument0.zw;
    ivec2 i = ivec2(floor_div(g.x,cell),floor_div(g.y,cell));
    uint sx = smooth_weight(g.x-i.x*cell,argument0.y);
    uint sy = smooth_weight(g.y-i.y*cell,argument0.y);
    uint left = lattice(i)*(256u-sy) + lattice(i+ivec2(0,1))*sy;
    uint right = lattice(i+ivec2(1,0))*(256u-sy) + lattice(i+ivec2(1,1))*sy;
    return int((left*(256u-sx)+right*sx)>>16u);
}
int radial_index(ivec2 p) {
    ivec2 delta = p - argument0.xy;
    if(any(greaterThanEqual(abs(delta),ivec2(argument0.z)))) return 255;
    uint n = uint(delta.x*delta.x + delta.y*delta.y);
    uint r2 = uint(argument0.z*argument0.z);
    if (n >= r2) return 255;
    uint q = 0u;
    for (int i=0;i<12;++i) { n <<= 1u; q <<= 1u; if(n>=r2) { n-=r2; q+=1u; } }
    int lo=0, hi=255;
    for (int i=0;i<8;++i) {
        int m=(lo+hi)/2;
        uint threshold=uint((2*m+1)*(2*m+1))*4096u;
        if (260100u*q >= threshold) lo=m+1; else hi=m;
    }
    return lo;
}
uint coverage(ivec2 p) {
    ivec2 d=p-rect.xy;
    if(any(lessThan(d,ivec2(0))) || any(greaterThanEqual(d,rect.zw))) return 0u;
    ivec2 at=d*source_size.zw/rect.zw;
    if(argument1.w != 0) at.y=argument1.w-1-at.y;
    return uint(floor(texelFetch(sampler2D(mask_image,point_sampler),at,0).r*255.0+0.5));
}
uvec4 source_pixel(ivec2 p) {
    ivec2 at=ivec2(floor_mod(p.x-rect.x+argument0.x,source_size.x),
        floor_mod(p.y-rect.y+argument0.y,source_size.y));
    if(argument1.z != 0) at.y=argument1.z-1-at.y;
    return uvec4(floor(texelFetch(sampler2D(source_image,point_sampler),at,0)*255.0+0.5));
}
void main() {
    ivec2 p=ivec2(floor(pixel));
    uvec4 c=uvec4(0u);
    if(control.x==30 || control.x==31) {
        int i=control.x==30?radial_index(p):noise_index(p);
        ivec4 entry=palette[i>>2];
        int lane=i&3;
        uint packed=uint(lane==0?entry.x:lane==1?entry.y:lane==2?entry.z:entry.w);
        c=uvec4(packed&255u,(packed>>8u)&255u,(packed>>16u)&255u,packed>>24u);
    }
    else if(control.x==32) {
        c=source_pixel(p);
        if(control.w != 0) c=scale255(c,coverage(p));
    } else if(control.x==33) {
        uint here=coverage(p);
        uint other=coverage(p+argument0.xy);
        if(here<=other) discard;
        c=uvec4(light); c.a=(c.a*(here-other)+127u)/255u;
    } else if(control.x==35) {
        c=uvec4(light); c.a=div255(c.a*coverage(p));
    } else {
        c=uvec4(particle_color);
        if(particle_streak != 0) {
            ivec2 d=particle_line.zw-particle_line.xy;
            ivec2 span=abs(d), signv=ivec2(d.x>0?1:-1,d.y>0?1:-1);
            bool xmajor=span.x>=span.y;
            int major=xmajor?span.x:span.y, minor=xmajor?span.y:span.x;
            int step=(xmajor?p.x-particle_line.x:p.y-particle_line.y)*(xmajor?signv.x:signv.y);
            if(step<0 || step>major) discard;
            int offset=major==0?0:(2*minor*step+major-1)/(2*major);
            int target=(xmajor?particle_line.y:particle_line.x)+(xmajor?signv.y:signv.x)*offset;
            if((xmajor?p.y:p.x)!=target) discard;
        }
    }
    if(c.a==0u && all(equal(c.rgb,uvec3(0u)))) discard;
    if(control.y==1 && control.z==0) c=scale255(uvec4(c.rgb,255u),c.a);
    if(argument1.x != 0) {
        uvec4 d=uvec4(floor(texelFetch(sampler2D(destination_image,point_sampler),
            ivec2(p.x,argument1.y-1-p.y),0)*255.0+0.5));
        if(control.y==1) c=min(uvec4(255u),d+c);
        else if(control.z!=0) c=min(uvec4(255u),c+scale255(d,255u-c.a));
        else {
            uint a=c.a;
            c=uvec4(div255(c.r*a+d.r*(255u-a)),div255(c.g*a+d.g*(255u-a)),
                div255(c.b*a+d.b*(255u-a)),a+div255(d.a*(255u-a)));
        }
    }
    frag_color=vec4(c)/255.0;
}
@end
@program backdrop backdrop_vs backdrop_fs
