@vs native_geometry_vs
layout(binding=0) uniform geometry_vertex_params { vec4 target; };
in vec2 corner;
in vec4 instance_rect;
in vec4 instance_clip;
in vec4 instance_uv;
in vec4 instance_tint;
in uint instance_flags;
in vec4 instance_p0;
in vec4 instance_p1;
out vec2 local_position;
flat out vec4 clip_rect;
flat out vec4 tint;
flat out vec4 geometry;
flat out vec4 params;
flat out vec4 extra;
flat out float kind;
void main() {
    vec2 lo=max(instance_rect.xy,instance_clip.xy);
    vec2 hi=min(instance_rect.xy+instance_rect.zw,instance_clip.zw);
    vec2 p=mix(lo,max(lo,hi),corner);
    local_position=p-instance_rect.xy;
    clip_rect=instance_clip- instance_rect.xyxy;
    tint=instance_tint; geometry=instance_uv; params=instance_p0; extra=instance_p1;
    kind=mod(float(instance_flags),256.0);
    gl_Position=vec4(p.x/target.x*2.0-1.0,(1.0-p.y/target.y*2.0)*target.z,0.0,1.0);
}
@end

@fs native_geometry_fs
layout(binding=1) uniform geometry_fragment_params { vec4 atlas_extent; };
layout(binding=0) uniform texture2D glyph_atlas;
layout(binding=0) uniform sampler glyph_sampler;
in vec2 local_position;
flat in vec4 clip_rect;
flat in vec4 tint;
flat in vec4 geometry;
flat in vec4 params;
flat in vec4 extra;
flat in float kind;
out vec4 frag_color;
@include_block native_cheap_coverage
float rounded_distance(vec2 p, vec2 extent, vec4 radii) {
    bool right=p.x>=extent.x*0.5;
    bool bottom=p.y>=extent.y*0.5;
    float radius=bottom ? (right ? radii.z : radii.w) : (right ? radii.y : radii.x);
    vec2 q=abs(p-extent*0.5)-extent*0.5+vec2(radius);
    return length(max(q,vec2(0.0)))+min(max(q.x,q.y),0.0)-radius;
}
float strip_cdf(float x,vec2 direction) {
    vec2 h=abs(direction)*0.5;
    if (x<=-h.x-h.y) return 0.0;
    if (x>=h.x+h.y) return 1.0;
    if (min(h.x,h.y)<0.000001) return clamp(0.5+x/(2.0*max(h.x,h.y)),0.0,1.0);
    vec4 q=max(vec4(x+h.x+h.y,x-h.x+h.y,x+h.x-h.y,x-h.x-h.y),vec4(0.0));
    return clamp((q.x*q.x-q.y*q.y-q.z*q.z+q.w*q.w)/(8.0*h.x*h.y),0.0,1.0);
}
float triangle_area(vec2 p,vec2 a,vec2 b,vec2 c) {
    vec2 vertices[8];
    vec2 clipped[8];
    vertices[0]=a-p; vertices[1]=b-p; vertices[2]=c-p;
    int count=3;
    for (int plane=0;plane<4;++plane) {
        int output_count=0;
        for (int j=0;j<8;++j) {
            if (j>=count) break;
            vec2 from=vertices[j];
            vec2 to=vertices[j+1==count ? 0 : j+1];
            float x=plane<2 ? from.x : from.y;
            float y=plane<2 ? to.x : to.y;
            float sign=mod(float(plane),2.0)==0.0 ? 1.0 : -1.0;
            float d=sign*x+0.5,e=sign*y+0.5;
            if (d>=0.0) clipped[output_count++]=from;
            if ((d>=0.0)!=(e>=0.0)) clipped[output_count++]=mix(from,to,d/(d-e));
        }
        count=output_count;
        for (int j=0;j<8;++j) {
            if (j>=count) break;
            vertices[j]=clipped[j];
        }
    }
    float area=0.0;
    for (int j=0;j<8;++j) {
        if (j>=count) break;
        vec2 a0=vertices[j],b0=vertices[j+1==count ? 0 : j+1];
        area+=a0.x*b0.y-a0.y*b0.x;
    }
    return clamp(abs(area)*0.5,0.0,1.0);
}
// Analytic minor-axis chords integrate both boundaries in thin/high-curvature
// pixels. These fixed Gauss-Legendre nodes do not emulate the CPU sample grid.
float ellipse_chord(float major, vec2 radii, float minor) {
    float t=abs(major)/radii.x;
    float h=radii.y*sqrt(max(0.0,((radii.x-abs(major))/radii.x)*(1.0+t)));
    return max(0.0,min(minor+0.5,h)-max(minor-0.5,-h));
}
float ellipse_area(vec2 p,vec2 radii) {
    if (radii.y>radii.x) { p=p.yx; radii=radii.yx; }
    float lo=max(p.x-0.5,-radii.x),hi=min(p.x+0.5,radii.x);
    float half_width=max(hi-lo,0.0)*0.5;
    float middle=(lo+hi)*0.5;
    float sum=0.0;
    sum+=0.1012285363*(ellipse_chord(middle-half_width*0.9602898565,radii,p.y)+ellipse_chord(middle+half_width*0.9602898565,radii,p.y));
    sum+=0.2223810345*(ellipse_chord(middle-half_width*0.7966664774,radii,p.y)+ellipse_chord(middle+half_width*0.7966664774,radii,p.y));
    sum+=0.3137066459*(ellipse_chord(middle-half_width*0.5255324099,radii,p.y)+ellipse_chord(middle+half_width*0.5255324099,radii,p.y));
    sum+=0.3626837834*(ellipse_chord(middle-half_width*0.1834346425,radii,p.y)+ellipse_chord(middle+half_width*0.1834346425,radii,p.y));
    return clamp(sum*half_width,0.0,1.0);
}
void main() {
    vec2 p=local_position;
    if (p.x<clip_rect.x || p.y<clip_rect.y || p.x>=clip_rect.z || p.y>=clip_rect.w) discard;
    if (kind>=8.0) {
        float coverage=cheap_coverage(p,extra.zw,geometry,kind-8.0,params.x);
        frag_color=vec4(tint.rgb,tint.a*coverage);
        return;
    }
    float coverage=0.0;
    if (kind==0.0 || kind==1.0) {
        float radius=length(p-geometry.xy);
        float width=max(length(vec2(dFdx(radius),dFdy(radius))),0.0001);
        coverage=clamp(0.5-(radius-params.x)/width,0.0,1.0);
        if (kind==1.0 && params.y>0.0) coverage=max(0.0,coverage-clamp(0.5-(radius-params.y)/width,0.0,1.0));
    } else if (kind==2.0) {
        vec2 a=p-geometry.xy;
        float along=dot(a,geometry.zw);
        float perpendicular=abs(a.x*geometry.w-a.y*geometry.z);
        float outside=max(extra.y-along,along-extra.z);
        float distance;
        if (dot(geometry.zw,geometry.zw)==0.0) distance=length(a)-params.x;
        else if (params.y>0.0) distance=length(vec2(max(outside,0.0),perpendicular))-params.x;
        else {
            vec2 q=vec2(outside,perpendicular-params.x);
            distance=length(max(q,vec2(0.0)))+min(max(q.x,q.y),0.0);
        }
        float width=max(length(vec2(dFdx(distance),dFdy(distance))),0.0001);
        coverage=clamp(0.5-distance/width,0.0,1.0);
        if (outside<=-0.5 && dot(geometry.zw,geometry.zw)>0.0) coverage=strip_cdf(params.x-perpendicular,geometry.zw)-strip_cdf(-params.x-perpendicular,geometry.zw);
    } else if (kind==3.0 || kind==4.0) {
        vec2 q=p-geometry.xy;
        float outer=rounded_distance(q,geometry.zw,params);
        if (kind==3.0) {
            float inner=1.0;
            if (min(geometry.z,geometry.w)>2.0*extra.x) inner=clamp(0.5-rounded_distance(q-vec2(extra.x),geometry.zw-vec2(2.0*extra.x),max(params-vec4(extra.x),vec4(0.0))),0.0,1.0);
            else inner=0.0;
            coverage=max(0.0,clamp(0.5-outer,0.0,1.0)-inner);
        } else {
            float t=clamp(outer/extra.x,0.0,1.0);
            coverage=outer>0.0 ? (1.0-t)*(1.0-t)*(1.0+2.0*t) : 0.0;
        }
    } else if (kind==5.0) {
        vec2 q=(p-geometry.xy)/params.xy;
        vec2 gradient=q/params.xy;
        float distance=(dot(q,q)-1.0)/max(2.0*length(gradient),0.000001);
        coverage=clamp(0.5-distance,0.0,1.0);
        if (min(params.x,params.y)<1.0 || max(params.x,params.y)>16.0*min(params.x,params.y)) coverage=ellipse_area(p-geometry.xy,params.xy);
    } else if (kind==6.0) coverage=triangle_area(p,geometry.xy,geometry.zw,params.xy);
    else if (kind==7.0) {
        vec2 q=p-geometry.xy;
        if (geometry.w>0.5) q=q.yx;
        if (q.x>=params.x && q.x<params.y) coverage=max(0.0,1.0-abs(geometry.z*q.x-q.y));
    }
    frag_color=vec4(tint.rgb,tint.a*coverage);
}
@end

@vs native_polygon_vs
layout(binding=0) uniform polygon_vertex_params { vec4 target; };
in vec2 position;
in float coverage;
in vec4 color;
out vec2 device_position;
out float edge_coverage;
out vec4 tint;
void main() {
    device_position=position; edge_coverage=coverage; tint=color;
    gl_Position=vec4(position.x/target.x*2.0-1.0,(1.0-position.y/target.y*2.0)*target.z,0.0,1.0);
}
@end

@fs native_polygon_fs
layout(binding=1) uniform polygon_fragment_params { vec4 clip_rect; };
in vec2 device_position;
in float edge_coverage;
in vec4 tint;
out vec4 frag_color;
void main() {
    if (device_position.x<clip_rect.x || device_position.y<clip_rect.y || device_position.x>=clip_rect.z || device_position.y>=clip_rect.w) discard;
    frag_color=vec4(tint.rgb,tint.a*clamp(edge_coverage,0.0,1.0));
}
@end
