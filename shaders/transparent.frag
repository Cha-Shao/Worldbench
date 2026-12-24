#version 440
#extension GL_GOOGLE_include_directive : require
#define WB_BLENDED 1
vec3 wbEnvironmentReflection(vec3 direction, bool ice, float visibility);
#include "voxel_surface.glsl"

// The reflection and the transmitted background share the scene's display
// range. Keep the Fresnel weight outside this function for traced hits.
vec3 wbEnvironmentReflection(vec3 direction, bool ice, float visibility) {
    bool lit = u.sunColor.w > .5;
    bool night = lit && u.envFlags.y > 1.5;
    vec3 zenith = lit ? u.skyColor.rgb * (night ? vec3(.55,.60,.72) : vec3(.84,.96,1.04))
                      : vec3(.46,.69,.95);
    vec3 horizon = lit ? u.horizonColor.rgb * (night ? .86 : 1.33) : vec3(1.1,1.2,1.3);
    vec3 ground = lit ? u.groundColor.rgb : vec3(.20,.26,.32);
    float height = pow(clamp(direction.y,0.,1.),.58);
    vec3 sky = mix(horizon,zenith,height);
    // Ice spreads a wider horizon and a softer solar lobe than glass.
    sky = mix(sky,ground,smoothstep(0.,ice ? .67 : .42,-direction.y));
    if (lit && u.envFlags.z > .5) {
        float haze = u.horizonColor.w;
        sky = mix(sky,horizon,exp(-abs(direction.y)*mix(8.,1.5,haze))*haze);
    }
    if (lit && u.envFlags.x < .5)
        sky = vec3(.06,.08,.11);
    vec3 sun = lit ? u.sunDirection.xyz : normalize(vec3(-.45,.85,.3));
    float alignment = clamp(dot(direction,sun),0.,1.);
    float halo = .25*pow(alignment,12.) + .8*pow(alignment,ice ? 48. : 95.);
    float lobe = (ice ? 7. : 15.) * pow(alignment,ice ? 240. : 1250.);
    vec3 light = lit ? u.sunColor.rgb*u.sunDirection.w : vec3(1.,.95,.9);
    float exposure = lit ? u.groundColor.w : 1.;
    vec3 radiance = (sky + light*halo*visibility) * exposure;
    // Retain the energy of the narrow solar peak until after Fresnel.
    // Tone mapping it as a diffuse color barely changes a clear texel.
    vec3 glint = light * (visibility*lobe*exposure);
    return radiance/(vec3(1.)+radiance*.35) + glint/(vec3(1.)+glint*.09);
}
