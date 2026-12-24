#version 440
// GLSL port of parts of Wicked Engine ssgiCS.hlsl.
// Copyright (c) 2026 Turánszki János. MIT, licenses/WickedEngine-MIT.txt.
// Reconstruct view normals and camera velocities from the resolved scene.
// The alpha channel stores linear eye depth. Zero depth denotes sky.
layout(location=0) out vec4 fragColor;
layout(std140,binding=0) uniform Post {
    vec4 shutter; // exposure, framebuffer Y sign, maximum extent, diffuse enabled
    vec4 pixel;   // inverse extent and aspect
    mat4 previousClip;
} u;
layout(binding=1) uniform sampler2D scene;
layout(binding=2) uniform sampler2D smoothScene;
vec4 fetchScene(vec2 uv) {
    return textureLod(scene,clamp(uv,u.pixel.xy*.5,vec2(1.)-u.pixel.xy*.5),0.);
}
vec3 positionAt(vec2 uv,float depth) {
    return vec3((uv*2.-1.)*vec2(u.pixel.z,1.)*.57735027,1.)*depth;
}
vec3 diffuseSample(vec3 p, vec3 n, vec2 uv, vec2 delta) {
    vec4 s=fetchScene(uv+delta);
    if(s.a<=0. || max(s.r,max(s.g,s.b))<.14) return vec3(0.);
    vec3 v=positionAt(uv+delta,s.a)-p;
    float occlusion=clamp(dot(n,v)-.025,0.,1.)*clamp(1.-abs(v.z)*.18,0.,1.);
    if(occlusion<=0.) return vec3(0.);
    // Short bounded DDA: reject foreground blockers on the segment.
    for(int k=1;k<=3;k++) {
        float t=float(k)*.25;
        float z=fetchScene(uv+delta*t).a;
        if(z>0. && z<mix(p.z,s.a,t)-.1) return vec3(0.);
    }
    return s.rgb*(occlusion/(1.+dot(v,v)*.35));
}
vec3 diffuse(vec3 p,vec3 n,vec2 uv) {
    vec3 sum=vec3(0.);
    float radius=min(72.,1.55/(u.pixel.y*p.z));
    for(int i=0;i<8;i++) {
        float angle=float(i)*.785398163;
        vec2 offset=vec2(cos(angle),sin(angle))*radius;
        sum+=diffuseSample(p,n,uv,u.pixel.xy*offset);
    }
    return sum*(.48/8.);
}
// Reproject a depth-scaled view ray into the preceding camera (GPU Gems 3,
// ch. 27). Directions at infinity undergo rotation but never translation.
// Surface-aware sampling avoids averaging the foreground into the sky.
vec3 integrateMotion(vec2 uv,vec4 center) {
    vec2 ndc=(uv*2.-1.)*vec2(1.,u.shutter.y);
    float depth=max(center.a,.0001);
    vec4 q=u.previousClip*vec4(ndc,1.,center.a>0.?1./depth:0.);
    if(q.w<.1) return center.rgb;
    vec2 pixels=(q.xy/q.w-ndc)*vec2(.5,.5*u.shutter.y)*u.shutter.x/u.pixel.xy;
    float extent=length(pixels);
    if(extent<.4) return center.rgb;
    float span=min(extent,u.shutter.z);
    vec2 stepUV=pixels*(span/extent)*u.pixel.xy;
    int taps=min(20,int(ceil(span*1.2)));
    float total=1.;
    vec3 sum=center.rgb;
    for(int i=1;i<=taps;i++) {
        float t=float(i)/float(taps);
        vec2 at=uv+stepUV*t;
        if(any(lessThan(at,vec2(0.))) || any(greaterThan(at,vec2(1.)))) break;
        vec4 s=textureLod(smoothScene,at,0.);
        if((center.a==0.)!=(s.a==0.)) break;
        float dz=abs(s.a-center.a)/max(.125,depth);
        if(dz>.14) break;
        float weight=(1.-.65*t*t)*(1.-smoothstep(.035,.14,dz));
        sum+=s.rgb*weight;
        total+=weight;
    }
    return sum/total;
}
void main() {
    vec2 uv=gl_FragCoord.xy*u.pixel.xy;
    vec4 center=fetchScene(uv);
    vec3 p=positionAt(uv,center.a);
    vec3 normal=cross(dFdy(p),dFdx(p));
    normal*=inversesqrt(max(1e-16,dot(normal,normal)));
    if(dot(normal,p)>0.) normal=-normal;
    vec3 color=center.rgb;
    if(u.shutter.w>.5 && p.z>.1 && p.z<80. && (u.pixel.w<.5 || p.z>24.))
        color+=diffuse(p,normal,uv)*(.3+min(center.rgb,vec3(.7)))*(1.-smoothstep(48.,80.,p.z))*
               (u.pixel.w>.5 ? smoothstep(24.,40.,p.z) : 1.);
    if(u.shutter.x>0.) color+=integrateMotion(uv,center)-center.rgb;
    fragColor=vec4(color,1.);
}
