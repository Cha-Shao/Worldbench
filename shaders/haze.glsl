// Single scattering around local emitters. Integrate a compact parabolic
// density along the visible ray segment, with a soft inverse-square core.
// The normalized antiderivative is 1/2 + 3x/4 - x^3/4 on [-1,1].
float wbIntegral(float x) {
    x = clamp(x,-1.,1.);
    return x*(.75-.25*x*x);
}
// Masks are exact 24-bit integers represented as floats. Secondary
// rays and the virtual mirror eye are independent of the camera tiles.
uint wbTile(vec3 direction) {
    if (u.lightCount.y <= 0. || u.effects.z > .5) return 0xffffffu;
    vec4 clip = u.mvp*vec4(direction,0.);
    if (clip.w <= .001) return 0xffffffu;
    vec2 ndc = clip.xy/clip.w;
    int x = clamp(int((ndc.x+1.)*8.),0,15);
    int y = clamp(int((ndc.y*u.envFlags.w+1.)*6.),0,11);
    return uint(u.lightMasks[x/4][x%4]) & uint(u.lightMasks[4+y/4][y%4]);
}
vec3 wbScatter(vec3 eye, vec3 ray, float limit, uint mask) {
    float haze = u.horizonColor.w;
    if (u.sunColor.w < .5 || u.envFlags.z < .5 || haze <= 0. || limit <= .001) return vec3(0.);
    vec3 sum = vec3(0.);
    float radius = 2.4 + 2.6*haze;
    for (int i=0; i<int(u.lightCount.x) && mask!=0u; ++i) {
        if ((mask&15u)==0u) { i+=3; mask>>=4; continue; }
        bool useLight = (mask&1u)!=0u;
        mask >>= 1;
        if (!useLight) continue;
        vec3 v = u.lamps[i].xyz-eye;
        float t = dot(v,ray);
        vec3 offset = v-t*ray;
        float d2 = dot(offset,offset);
        float halfChord2 = radius*radius-d2;
        // Do not brighten the silhouette of an opaque object in front
        // of the lamp. Ease into contact over the emitter's own half-cell.
        if (halfChord2 <= 0. || t < -radius || t > limit+.55) continue;
        float inv = inversesqrt(max(.0001,halfChord2));
        float path = wbIntegral((limit-t)*inv)-wbIntegral(-t*inv);
        float shape = halfChord2/(radius*radius);
        float w = path*shape*shape*smoothstep(-.55,.1,limit-t)/(1.+d2*1.45);
        uint rgb = uint(u.lamps[i].w);
        sum += vec3(rgb&255u,(rgb>>8u)&255u,rgb>>16u)*(w/127.);
    }
    sum *= (.30+.85*haze)*haze*u.groundColor.w;
    return sum/(1.+sum*1.35);
}
