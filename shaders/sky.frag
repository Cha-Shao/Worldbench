#version 440
#extension GL_GOOGLE_include_directive : require
layout(location=0) in vec3 direction;
layout(location=0) out vec4 fragColor;
layout(std140,binding=0) uniform Scene {mat4 mvp;vec4 camera;vec4 brush;vec4 params;vec4 selection;vec4 flags;vec4 sunDirection;vec4 skyColor;vec4 groundColor;vec4 sunColor;vec4 horizonColor;vec4 envFlags;mat4 inverseView;mat4 shadowNearMatrix;mat4 shadowFarMatrix;mat4 reflectionMatrix;vec4 water;vec4 effects;vec4 shadowData;vec4 skyEffects;float skyTextureEnabled;float textureAnisotropy;float transparentWater;vec4 waterFog;vec4 waterFogColor;vec4 waterTint;vec4 waterReflectionTint;vec4 waterFoamColor;vec4 renderData;mat4 model;mat4 brushInverse;vec4 lightCount;vec4 lamps[24];vec4 lightMasks[7];} u;
#include "haze.glsl"
layout(binding=5) uniform sampler2D skyTexture;
const float PI=3.14159265359;
float cloudHash(vec2 p){
    // Hash integer lattice corners. Reassociation of floating-point
    // products can otherwise give two values to the same shared corner.
    uvec2 cell=uvec2(ivec2(p));
    uint h=cell.x*0x9e3779b9u+cell.y*0x85ebca6bu;
    h=(h^(h>>16u))*0x7feb352du;
    h=(h^(h>>15u))*0x846ca68bu;
    return float((h^(h>>16u))>>8u)*(1.0/16777216.0);
}
float cloudNoise(vec2 p){
    vec2 i=floor(p), f=fract(p);
    f=f*f*f*(f*(f*6.0-15.0)+10.0);
    float a=cloudHash(i), b=cloudHash(i+vec2(1,0));
    float c=cloudHash(i+vec2(0,1)), d=cloudHash(i+vec2(1,1));
    return mix(mix(a,b,f.x),mix(c,d,f.x),f.y);
}
float cloudField(vec2 p){
    float n=cloudNoise(p)*.62;
    n+=cloudNoise(p*2.07+vec2(17.2,-8.4))*.28;
    n+=cloudNoise(p*4.13+vec2(-4.7,23.1))*.10;
    return n;
}
void main(){
    vec3 ray=normalize(direction);
    bool night=u.envFlags.y>1.5;
    bool disc=mod(u.envFlags.y,2.0)>.5;
    float height=pow(clamp(ray.y,0.0,1.0),.58);
    vec3 zenith=u.skyColor.rgb*(night ? vec3(.55,.60,.72) : vec3(.84,.96,1.04));
    vec3 horizon=u.horizonColor.rgb*(night ? .86 : 1.33);
    vec3 color=u.envFlags.x>.5 ? mix(horizon,zenith,height) : vec3(.06,.08,.11);
    if(ray.y<0.0 && u.envFlags.x>.5)color=mix(horizon,u.groundColor.rgb,clamp(-ray.y*1.65,0.0,1.0));
    float alignment=max(0.0,dot(ray,u.sunDirection.xyz));
    if(u.envFlags.z>.5){
        float haze=u.horizonColor.w;
        color=mix(color,horizon,exp(-abs(ray.y)*mix(8.0,1.5,haze))*haze);
    }
    if(night && u.envFlags.x>.5 && ray.y>0.0){
        // Stereographic coordinates have no longitude seam or singularity at the pole.
        vec2 star=ray.xz/(1.0+ray.y)*360.0;
        float seed=cloudHash(floor(star));
        color+=vec3(.93,.96,1.0)*smoothstep(.979,1.0,seed)*
               (1.0-smoothstep(.04,.30,length(fract(star)-.5)))*smoothstep(.02,.32,ray.y);
    }
    if(disc){
        float halo=pow(alignment,10.0)*.15+pow(alignment,95.0)*.64+pow(alignment,640.0)*1.2;
        float disk=smoothstep(.99965,.99985,alignment);
        color+=u.sunColor.rgb*u.sunDirection.w*(halo+disk*(night ? 8.0 : 2.0));
    }
    if(u.skyTextureEnabled>.5 && u.envFlags.x>.5){
        float longitude=atan(ray.z,ray.x)/(2.0*PI)+.5;
        float latitude=.5-asin(clamp(ray.y,-1.0,1.0))/PI;
        color=texture(skyTexture,vec2(longitude,latitude)).rgb;
        if(night)color*=vec3(.018,.038,.095);
    }
    if(u.skyEffects.w>.5 && u.skyTextureEnabled<.5 && ray.y>0.0){
        // Project onto a shallow dome. Cloud banks shrink towards the horizon.
        vec2 drift=u.shadowData.w*vec2(.003,-.0018);
        vec2 p=ray.xz*(3.3/(ray.y+.135))+drift+vec2(11.7,7.4);
        float field=cloudField(p)+.045*(cloudNoise(p*9.6)-.5);
        float density=clamp(u.shadowData.z,0.0,1.0);
        float cover=smoothstep(.72-.31*density,.86-.31*density,field);
        float veil=smoothstep(.36,.78,cloudNoise(p*vec2(.28,1.4)+7.2))*.23;
        float opacity=clamp((cover+veil)*smoothstep(.0,.08,ray.y)*min(1.0,density*4.0),0.0,1.0);
        float edge=clamp((field-cloudNoise(p+u.sunDirection.xz*.14))*.8+.55,0.0,1.0);
        vec3 tint=night ? mix(zenith,horizon,edge) :
            mix(vec3(.77,.87,1.03),vec3(1.62),edge+alignment*.15);
        color=mix(color,tint,opacity);
    }
    color*=u.groundColor.w;
    fragColor=vec4(u.skyTextureEnabled>.5 ? pow(color/(vec3(1.0)+color),vec3(1.0/2.2)) : color/(vec3(1.0)+color*.35),0);
    fragColor.rgb+=wbScatter(u.camera.xyz,ray,4096.,wbTile(ray));
}
