@vs layer_shadow_vs
layout(binding=0) uniform shadow_vertex {
    vec4 viewport;
    vec4 strip;
};
in vec2 corner;
out vec2 pixel;
void main() {
    pixel = strip.xy + corner * strip.zw;
    gl_Position = vec4(pixel.x * 2.0 / viewport.x - 1.0,
        (pixel.y * 2.0 / viewport.y - 1.0) * viewport.z, 0.0, 1.0);
}
@end
@fs layer_shadow_fs
layout(binding=1) uniform shadow_fragment {
    ivec4 origins;
    ivec4 steps;
    ivec4 shape;
    ivec4 options;
    ivec4 tint;
    ivec4 source;
};
layout(binding=0) uniform texture2D child;
layout(binding=0) uniform sampler point_sampler;
in vec2 pixel;
out vec4 frag_color;
uvec2 add64(uvec2 a, uvec2 b) {
    uint lo = a.x + b.x;
    return uvec2(lo, a.y + b.y + uint(lo < a.x));
}
uvec2 neg64(uvec2 a) { return add64(~a, uvec2(1u,0u)); }
uvec2 mul64(uint a, uint b) {
    uint a0=a&65535u, a1=a>>16u, b0=b&65535u, b1=b>>16u;
    uint w0=a0*b0, t=a1*b0+(w0>>16u);
    uint w1=t&65535u, w2=t>>16u;
    w1+=a0*b1;
    return uvec2((w1<<16u)|(w0&65535u),a1*b1+w2+(w1>>16u));
}
bool le64(uvec2 a, uvec2 b) { return a.y<b.y || (a.y==b.y && a.x<=b.x); }
uvec2 advance64(uvec2 a, int d, uint k) {
    uvec2 p=mul64(uint(d<0 ? -d : d),k);
    return add64(a,d<0 ? neg64(p) : p);
}
int coordinate(uvec2 a, int extent, int apron) {
    if ((a.y&2147483648u)!=0u) {
        if (apron==0 || a.y!=4294967295u || a.x<uint(-apron)) return -2147483647;
    } else if (a.y!=0u || a.x>=uint(extent*65536+apron)) return -2147483647;
    return int(a.x);
}
uint root64(uvec2 value) {
    uint r=0u;
    for (uint bit=4194304u;bit!=0u;bit>>=1u) {
        uint t=r+bit;
        if (le64(mul64(t,t),value)) r=t;
    }
    return r;
}
uint cube_high(uint x) {
    uvec2 square=mul64(x,x);
    uvec2 low=mul64(square.x,x);
    return low.y+square.y*x;
}
int falloff(int distance, int blur) {
    if (distance>=768*blur) return 0;
    if (distance<=-768*blur) return 255;
    int numerator=distance*128;
    int x=numerator/blur-int(numerator<0 && numerator%blur!=0);
    uint ax=uint(abs(x));
    int cover;
    if (ax>=98304u) cover=0;
    else if (ax>=32768u) cover=int(cube_high(98304u-ax)/6u);
    else cover=32768-3*int(ax)/4+int(cube_high(ax)/3u);
    if (x<0) cover=65536-cover;
    return (cover*255+32768)/65536;
}
bool filled(ivec2 p) {
    int margin=3*shape.w, r=shape.z;
    p-=ivec2(margin);
    if (any(lessThan(p,ivec2(0))) || any(greaterThanEqual(p,shape.xy))) return false;
    int edge=min(p.y,shape.y-1-p.y), inset=0;
    if (edge<r) {
        uint square=uint(r*r-(r-edge)*(r-edge));
        uint root=0u;
        for (uint bit=8192u;bit!=0u;bit>>=1u) {
            uint t=root+bit;
            if (t*t<=square) root=t;
        }
        inset=r-int(root);
    }
    return p.x>=inset && p.x<shape.x-inset;
}
int mask_tap(ivec2 p) {
    ivec2 size=shape.xy+ivec2(6*shape.w);
    if (any(lessThan(p,ivec2(0))) || any(greaterThanEqual(p,size))) return 0;
    bool fill=filled(p);
    if (shape.w==0) return options.z==0 && fill ? 255 : 0;
    if (options.z!=0 && fill) return 0;
    ivec2 q=abs(2*p+ivec2(1)-size)-(shape.xy-ivec2(2*shape.z));
    int outer;
    if (q.x>0 && q.y>0) {
        uvec2 square=add64(mul64(uint(q.x),uint(q.x)),mul64(uint(q.y),uint(q.y)));
        square=uvec2(square.x<<14u,(square.y<<14u)|(square.x>>18u));
        outer=int(root64(square));
    } else outer=max(q.x,q.y)*128;
    return falloff(outer-256*shape.z,shape.w);
}
ivec4 tap(ivec2 p) {
    ivec2 extent=options.w==0 ? shape.xy+ivec2(6*shape.w) : shape.xy;
    if (any(lessThan(p,ivec2(0))) || any(greaterThanEqual(p,extent))) return ivec4(0);
    if (options.w==0) return ivec4(mask_tap(p));
    if (source.z!=0) p.y=source.z-1-p.y;
    return ivec4(floor(texelFetch(sampler2D(child,point_sampler),p,0)*255.0+0.5));
}
ivec4 lerp8(ivec4 a, ivec4 b, int f) { return (a*(256-f)+b*f+128)/256; }
ivec4 scale255(ivec4 a, int m) {
    ivec4 v=a*m+128;
    return (v+v/256)/256;
}
void main() {
    uint k=uint(int(floor(pixel.x))-steps.z);
    int apron=options.x!=0 ? 32768 : 0;
    ivec2 extent=options.w==0 ? shape.xy+ivec2(6*shape.w) : shape.xy;
    int u=coordinate(advance64(uvec2(origins.xy),steps.x,k),extent.x,apron);
    int v=coordinate(advance64(uvec2(origins.zw),steps.y,k),extent.y,apron);
    if (u==-2147483647 || v==-2147483647) discard;
    ivec4 value;
    if (options.x==0) value=tap(ivec2(u/65536,v/65536));
    else {
        ivec2 biased=ivec2(u,v)+ivec2(32768);
        ivec2 p=biased/65536-ivec2(1), f=(biased/256)&ivec2(255);
        value=lerp8(lerp8(tap(p),tap(p+ivec2(1,0)),f.x),
            lerp8(tap(p+ivec2(0,1)),tap(p+ivec2(1,1)),f.x),f.y);
    }
    if (options.w==0) {
        int alpha=scale255(ivec4(value.a),tint.a).a;
        alpha=scale255(ivec4(alpha),options.y).a;
        value=scale255(ivec4(tint.rgb,255),alpha);
    } else value=scale255(value,options.y);
    frag_color=vec4(value)/255.0;
}
@end
@program layer_shadow layer_shadow_vs layer_shadow_fs
