#version 440
layout(location=0) in vec3 position;
layout(location=4) in vec3 instanceOffset;
layout(location=1) in vec3 normal;
layout(location=2) in vec4 color;
layout(location=3) in vec2 texcoord;
layout(location=3) out vec2 textureUV;
layout(location=4) flat out vec2 atlasTile;
layout(location=0) out vec3 worldPos;
layout(location=1) out vec3 faceNormal;
layout(location=2) out vec4 baseColor;
layout(location=5) out vec3 blockLight;
layout(std140,binding=0) uniform Scene {mat4 mvp;vec4 camera;vec4 brush;vec4 params;vec4 selection;vec4 flags;vec4 sunDirection;vec4 skyColor;vec4 groundColor;vec4 sunColor;vec4 horizonColor;vec4 envFlags;mat4 inverseView;mat4 shadowNearMatrix;mat4 shadowFarMatrix;mat4 reflectionMatrix;vec4 water;vec4 effects;vec4 shadowData;vec4 skyEffects;float skyTextureEnabled;float textureAnisotropy;float transparentWater;float navigationRays;vec4 waterFog;vec4 waterFogColor;vec4 waterTint;vec4 waterReflectionTint;vec4 waterFoamColor;vec4 renderData;mat4 model;mat4 brushInverse;vec4 lightCount;vec4 lamps[24];vec4 lightMasks[7];} u;
void main(){
    // MSAA can shade a covered sample whose pixel centre lies outside the face.
    // The original inset UV identifies the tile even when the centre crosses it.
    atlasTile=floor(texcoord*u.renderData.z/32.0)*32.0;
    textureUV=texcoord;worldPos=position+instanceOffset;faceNormal=normal;if(u.renderData.y>.5){worldPos=(u.model*vec4(position,1)).xyz;faceNormal=normalize(transpose(inverse(mat3(u.model)))*normal);}baseColor=color;
    blockLight=vec3(0);
    if(color.a>5.0){
        int rgb=int(color.a-5.0);
        blockLight=vec3(float(rgb&255),float((rgb>>8)&255),float((rgb>>16)&255))*(1.65/255.0);
        baseColor.a=1.0;
    }
    gl_Position=u.mvp*vec4(worldPos,1.0);
    // Keep a tiny distant lamp from alternating between zero and one
    // covered samples. Expand only its raster footprint, preserving depth,
    // visibility, shadow geometry, ray geometry and actual world position.
    if (texcoord.x<=-2. && color.a>1. && color.a<=2.25 && abs(u.renderData.w)>1.) {
        int bits=int(-texcoord.x-2.);
        vec3 corner=vec3(float(bits&1),float((bits>>1)&1),float((bits>>2)&1))-.5;
        if(u.renderData.y>.5) corner=mat3(u.model)*corner;
        float diameter=abs(u.renderData.w)*.8660254*length(corner)*1.1547005/max(1.,gl_Position.w);
        float scale=clamp(2.1/max(.001,diameter),1.,4.);
        vec4 offset=u.mvp*vec4(corner,0.);
        gl_Position.xy+=(offset.xy-gl_Position.xy*(offset.w/max(1.,gl_Position.w)))*(scale-1.);
        float energy=color.a==2.25 ? .2 : color.a-1.;
        baseColor.a=1.+energy/(scale*scale);
    }
}
