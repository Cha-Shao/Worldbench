#version 440
// GLSL port of parts of Wicked Engine ssgiCS.hlsl and motionblurCS.hlsl.
// Copyright (c) 2026 Turánszki János. MIT, licenses/WickedEngine-MIT.txt.
// Reconstruct view normals and camera velocities from the resolved scene.
// The alpha channel stores linear eye depth. Zero depth denotes sky.
layout(location=0) out vec4 fragColor;
layout(std140,binding=0) uniform Post {
    vec4 shutter; // translation, radial flight, diffuse enabled
    vec4 pixel;   // inverse extent and aspect
} u;
layout(binding=1) uniform sampler2D scene;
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
// DepthCmp, SpreadCmp and SampleWeight from Wicked Engine. Use eye-space
// depth and normalized shutter lengths, with symmetric pairs around the pixel.
float sampleWeight(float centerDepth,float sampleDepth,float offsetLen,float sampleSpread) {
    float scale=2./max(.1,centerDepth);
    vec2 depthCmp=clamp(.5+vec2(scale,-scale)*(sampleDepth-centerDepth),0.,1.);
    vec2 spreadCmp=clamp(6.*(vec2(1.,sampleSpread)-offsetLen)+1.,0.,1.);
    return dot(depthCmp,spreadCmp);
}
void main() {
    vec2 uv=gl_FragCoord.xy*u.pixel.xy;
    vec4 center=fetchScene(uv);
    vec3 p=positionAt(uv,center.a);
    vec3 normal=cross(dFdy(p),dFdx(p));
    normal*=inversesqrt(max(1e-16,dot(normal,normal)));
    if(dot(normal,p)>0.) normal=-normal;
    vec3 color=center.rgb;
    if(u.shutter.w>.5 && p.z>.1 && p.z<80.)
        color+=diffuse(p,normal,uv)*(.3+min(center.rgb,vec3(.7)))*(1.-smoothstep(48.,80.,p.z));
    vec2 velocity=u.shutter.xy+(uv-.5)*u.shutter.z;
    if(length(velocity/u.pixel.xy)>.25) {
        vec3 sum=vec3(0.);
        float total=0.;
        float depth=center.a==0.?65504.:center.a;
        for(int i=-6;i<=6;i++) {
            float t=float(i)/6.;
            vec4 s=fetchScene(uv+t*velocity);
            float z=s.a==0.?65504.:s.a;
            float weight=sampleWeight(depth,z,abs(t),clamp(depth/z,.1,2.));
            weight*=(1.-.55*t*t)/(1.+abs(z-depth)*2./max(.5,depth));
            sum+=s.rgb*weight;
            total+=weight;
        }
        color+=sum/max(.001,total)-center.rgb;
    }
    fragColor=vec4(color,1.);
}
