// A reduced-resolution irradiance buffer. Hardware depth testing chooses
// the receiver, including when the camera is inside a translucent volume.
struct Receiver {
    float4 irradiance : SV_Target0;
    float4 surface : SV_Target1;
};

Receiver main(SPIRV_Cross_Input v) {
    float3 p = v.worldPos, relative = p - u_camera.xyz;
    float d2 = dot(relative, relative);
    if (d2 > 44.*44.) discard;
    if (v.atlasTile.x >= 0 && abs(v.baseColor.a-3.) > .5) {
        float alpha = atlas.SampleLevel(_atlas_sampler, v.textureUV, 0.).a;
        if (alpha * saturate(abs(v.baseColor.a)) < (v.baseColor.a < 0 ? .35 : .05)) discard;
    }
    float3 n = normalize(v.faceNormal);
    float3 tangent = normalize(cross(abs(n.y) > .9 ? float3(1,0,0) : float3(0,1,0), n));
    float3 bitangent = cross(n,tangent);
    float3 ambient = lerp(u_groundColor.rgb, u_skyColor.rgb, n.y*.5+.5)*u_skyColor.w;
    // Stratify a cosine hemisphere. Rotate neighboring probes by different
    // angles to avoid repeating projected silhouettes on large flat floors.
    // Stable world-space stratification keeps the sample pattern attached
    // to receivers as the camera moves. Quantize locally on each face.
    float3 cell = floor((p - n*.0125)*3.);
    float spin = 6.2831853 * frac(dot(cell, float3(.754877666, .438579, .569840296)));
    float3 delta = 0;
    const uint samples = u_navigationRays > .5 ? 6u : (d2 < 16.*16. ? 24u : 16u);
    [loop] for (uint i=0; i<samples; ++i) {
        float r2 = (float(i)+.5)/samples;
        float angle = spin + 2.39996323*float(i);
        float3 direction = n*sqrt(1.-r2) + (tangent*cos(angle)+bitangent*sin(angle))*sqrt(r2);
        float t;
        float3 bounce = wbRadiance(p,n,direction,9.,false,t);
        float coverage = 1.-smoothstep(.05,8.5,t);
        delta += coverage*(min(bounce,3.)*.48 - ambient*.68);
    }
    Receiver result;
    result.irradiance = float4(delta/samples,1.);
    // Camera-relative positions preserve precision in remote quadrants.
    result.surface = float4(relative,wbPackNormal(n));
    return result;
}
