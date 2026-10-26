@block native_cheap_coverage
float cheap_coverage(vec2 local,vec2 extent,vec4 glyph_uv,float kind,float radius) {
    float coverage=1.0;
    if (kind==1.0) {
        if (local.x>=1.0 && local.y>=1.0 && local.x<extent.x-1.0 && local.y<extent.y-1.0) discard;
    } else if (kind==2.0 && radius>0.0) {
        vec2 q=max(abs(local-extent*0.5)-(extent*0.5-vec2(radius))+vec2(0.5),vec2(0.0));
        float distance=length(q)-radius;
        float width=max(length(vec2(dFdx(distance),dFdy(distance))),0.0001);
        if (q.x>0.0 && q.y>0.0) coverage=clamp(0.5-distance/width,0.0,1.0);
    } else if (kind==3.0) {
        vec2 uv=(glyph_uv.xy+local/extent*glyph_uv.zw)/atlas_extent.xy;
        coverage=texture(sampler2D(glyph_atlas,glyph_sampler),uv).r;
    }
    return coverage;
}
@end
