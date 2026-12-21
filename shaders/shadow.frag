#version 440
layout(location=0) in vec2 uv;
layout(location=1) in float alpha;
layout(binding=1) uniform sampler2D atlas;
layout(location=0) out float depth;
void main(){
    vec2 size=vec2(textureSize(atlas,0));
    float lod=clamp(log2(max(1.0,length(fwidth(uv)*size))),0.0,5.0);
    // Keep the PCF caster in its own atlas tile, even when a whole
    // leaf/grass texture fits in a single texel of the shadow map.
    vec2 sampleUV=uv;
    if(size.x>=32.0){
        vec2 tile=floor(uv*size/32.0)*32.0;
        float border=.5*exp2(ceil(lod));
        sampleUV=clamp(uv,(tile+border)/size,(tile+32.0-border)/size);
    }
    float coverage=uv.x<0.0 ? 1.0 : textureLod(atlas,sampleUV,lod).a;
    if(min(1.0,abs(alpha))*coverage<(alpha<0.0 ? .35 : .05))discard;
    depth=gl_FragCoord.z;
}
