@block native_cheap_coverage
float cheap_coverage(vec2 local,vec2 extent,vec4 glyph_uv,float kind,float radius) {
    float coverage=1.0;
    if (kind==2.0 && radius>0.0) {
        vec2 q=max(abs(local-extent*0.5)-(extent*0.5-vec2(radius))+vec2(0.5),vec2(0.0));
        float distance=length(q)-radius;
        float width=max(length(vec2(dFdx(distance),dFdy(distance))),0.0001);
        if (q.x>0.0 && q.y>0.0) coverage=clamp(0.5-distance/width,0.0,1.0);
    } else if (kind==1.0 && radius>0.0) {
        /* rmgui_draw_fill_rounded rows: inset r-isqrt(r^2-(r-edge)^2). */
        ivec2 at=ivec2(floor(local)),size=ivec2(extent);
        int r=int(radius),edge=min(at.y,size.y-1-at.y),inset=0;
        if (edge<r) {
            int cy=r-edge,value=r*r-cy*cy,root=min(int(sqrt(float(value))),r);
            while (root>0 && root*root>value) --root;
            while (root<r && (root+1)*(root+1)<=value) ++root;
            inset=r-root;
        }
        if (at.x<inset || at.x>=size.x-inset) coverage=0.0;
    } else if (kind==3.0) {
        vec2 uv=(glyph_uv.xy+local)/atlas_extent.xy;
        coverage=texture(sampler2D(glyph_atlas,glyph_sampler),uv).r;
    }
    return coverage;
}
@end
