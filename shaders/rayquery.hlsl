// Included only in the SM 6.5 pixel shaders baked by scripts/bake-dxr.py.
// Mesh buffers are the same immutable allocations used by the raster passes.
// Each TLAS instance points at one descriptor + index layout, not at a CPU object.
RaytracingAccelerationStructure wbScene : register(t4);
StructuredBuffer<uint4> wbMetadata : register(t5);
Texture2D<float4> wbAtlas : register(t6);
Texture2D<float4> wbIrradiance : register(t7);
Texture2D<float4> wbReceivers : register(t8);
Texture2D<float4> wbSky : register(t9);
ByteAddressBuffer wbBuffers[4096] : register(t0,space1);
Texture2D<float4> wbSurfaces[16384] : register(t0,space2);
SamplerState wbLinear : register(s4);

struct WbHit {
    float3 color;
    float3 normal;
    float3 light;
    float opacity;
};

uint wbIndex(uint4 meta, uint k) {
    if (meta.z == 0) return k;
    uint byteOffset = meta.y + k * meta.z;
    uint indices = wbBuffers[NonUniformResourceIndex(meta.x & 65535)].Load(byteOffset & ~3u);
    return meta.z == 4 ? indices : ((indices >> ((byteOffset & 2u) * 8)) & 65535);
}

float3 wbIncident(float a) {
    uint light = uint(max(0., a - 5.));
    return float3(light & 255, (light >> 8) & 255, (light >> 16) & 255) * (1.65 / 255.);
}

WbHit wbMaterial(uint id, uint prim, float2 bary, float lod) {
    uint4 m = wbMetadata[id];
    uint slot = m.x & 65535;
    uint page = m.x >> 16;
    float3 weights = float3(1.0 - bary.x - bary.y, bary);
    float4 color = 0;
    float2 uv = 0;
    float3 N = 0, local = 0;
    [unroll] for (uint i = 0; i < 3; ++i) {
        uint offset = min(wbIndex(m, prim * 3 + i), m.w-1) * 48;
        float4 v = asfloat(wbBuffers[NonUniformResourceIndex(slot)].Load4(offset + 24));
        local += weights[i] * wbIncident(v.a);
        if (v.a > 5) v.a = 1;
        color += weights[i] * v;
        uv += weights[i] * asfloat(wbBuffers[NonUniformResourceIndex(slot)].Load2(offset + 40));
        N += weights[i] * asfloat(wbBuffers[NonUniformResourceIndex(slot)].Load3(offset + 12));
    }
    float4 texel = 1;
    if (page) {
        texel = wbSurfaces[NonUniformResourceIndex(page - 1)].SampleLevel(wbLinear, uv, lod);
    } else if (uv.x >= 0 && u_renderData.z > 1) {
        float size = u_renderData.z;
        float border = .5 * exp2(ceil(lod));
        float2 tile = floor(uv * size / 32.) * 32.;
        uv = clamp(uv * size, tile + border, tile + 32. - border) / size;
        texel = wbAtlas.SampleLevel(wbLinear, uv, lod);
    }
    WbHit hit;
    hit.color = texel.rgb * color.rgb;
    float emission = saturate(page ? (1.-texel.a)*1.25 : abs(color.a)-1.);
    hit.normal = N;
    hit.light = local + emission * 1.45;
    hit.opacity = page ? 1. : texel.a * saturate(abs(color.a)) - (color.a < 0 ? .35 : .05);
    return hit;
}

RayDesc wbRay(float3 origin, float3 normal, float3 ray, float lengthLimit) {
    RayDesc r;
    // At distant world coordinates move at least a few ULPs off the surface.
    float bias = max(.002, max(abs(origin.x),max(abs(origin.y),abs(origin.z))) * 4.e-7);
    r.Origin = origin + normal * bias;
    r.Direction = ray;
    r.TMin = .001;
    r.TMax = lengthLimit;
    return r;
}

// Alpha-tested leaves, fences and grass commit only solid texels. The compiler
// discards the color/normal loads for these opacity-only candidate queries.
#define WB_PROCEED(q) while (q.Proceed()) { \
    if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && \
        wbMaterial(q.CandidateInstanceID(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), 0.).opacity >= 0.) \
        q.CommitNonOpaqueTriangleHit(); \
}

float wbLightRay(float3 p, float3 n, float3 ray, float limit) {
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    q.TraceRayInline(wbScene, RAY_FLAG_NONE, 255, wbRay(p,n,ray,limit));
    WB_PROCEED(q)
    return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? 0. : 1.;
}

float wbSun(float3 p, float3 normal, float raster) {
    float distanceToEye = distance(u_camera.xyz, p);
    if (distanceToEye >= 96 || u_effects.x < .5 || u_sunDirection.w <= 0 ||
        dot(normal, u_sunDirection.xyz) <= 0) return raster;
    float3 sun = normalize(u_sunDirection.xyz);
    float3 n = normalize(normal);
    float light = wbLightRay(p,n,sun,104.);
    // Near the eye resolve the solar disc without a temporal history buffer.
    // Far occlusion from outside the acceleration volume stays in the cascades.
    if (distanceToEye < 32. && u_navigationRays < .5) {
        float3 tangent = normalize(cross(abs(sun.y) > .9 ? float3(1,0,0) : float3(0,1,0), sun));
        float3 bitangent = cross(sun, tangent);
        float a = wbLightRay(p,n,sun + tangent*.005,104.);
        float b = wbLightRay(p,n,sun - (tangent*.5 + bitangent*.866)*.005,104.);
        float c = wbLightRay(p,n,sun - (tangent*.5 - bitangent*.866)*.005,104.);
        light = lerp((light+a+b+c)*.25, light, smoothstep(22.,32.,distanceToEye));
    }
    return lerp(light * lerp(.45,1.,smoothstep(0.,.45,raster)), raster, smoothstep(64.,96.,distanceToEye));
}

float3 wbRadiance(float3 p, float3 n, float3 ray, float radius, bool reflection, out float t) {
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    q.TraceRayInline(wbScene, RAY_FLAG_NONE, 255, wbRay(p,n,ray,radius));
    WB_PROCEED(q)
    t = radius;
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return 0;
    t = q.CommittedRayT();
    float lod = reflection ? clamp(log2(max(1., t*.09)),0.,3.) : 3.;
    WbHit hit = wbMaterial(q.CommittedInstanceID(), q.CommittedPrimitiveIndex(),
                           q.CommittedTriangleBarycentrics(), lod);
    float3 N = mul(hit.normal,(float3x3)q.CommittedWorldToObject3x4());
    N = dot(N,N) < 1e-8 ? -ray : normalize(N);
    if (dot(N,ray) > 0) N = -N;
    if (u_sunColor.w < .5)
        return hit.color * (.52 + .48 * saturate(dot(N,normalize(float3(-.45,.85,.3)))) + .5 * hit.light);
    float3 ambient = lerp(u_groundColor.rgb, u_skyColor.rgb, N.y*.5+.5) * u_skyColor.w;
    float direct = saturate(dot(N,u_sunDirection.xyz)) * u_sunDirection.w;
    if (direct > 0 && u_effects.x > .5)
        direct *= wbLightRay(p + ray*t, N, u_sunDirection.xyz, 76.);
    return hit.color * (ambient + u_sunColor.rgb*direct + hit.light);
}

float3 wbReflect(float3 p, float3 normal, float3 ray, float3 sky) {
    float d = distance(p,u_camera.xyz);
    // Water already supplies the projected distant scene on a local miss.
#ifndef WB_WATER_PASS
    if (u_skyTextureEnabled > .5 && u_envFlags.x > .5 && ray.y > 0) {
        float2 uv = float2(atan2(ray.z,ray.x)*.159154943+.5, .5-asin(clamp(ray.y,-1.,1.))*.318309886);
        float3 radiance = wbSky.SampleLevel(wbLinear,uv,0).rgb * u_groundColor.w;
        if (u_envFlags.y > 1.5) radiance *= float3(.018,.038,.095);
        sky = pow(max(0.,radiance/(1.+radiance)), 1./2.2) + max(0.,sky-1.);
    }
#endif
    if (d >= 112.) return sky;
    float t;
    float3 radiance = wbRadiance(p,normalize(normal),normalize(ray),96.,true,t);
    if (u_sunColor.w > .5) {
        radiance *= u_groundColor.w;
        radiance /= (1. + .35*radiance);
    }
    return lerp(radiance,sky,max(smoothstep(76.,96.,t),smoothstep(80.,112.,d)));
}

// Ten bits of octahedral normal, plus one so that zero denotes an empty pixel.
// Half floats represent every one of these integer values exactly.
float2 wbFold(float2 xy) {
    return (1.-abs(xy.yx))*float2(xy.x>=0 ? 1. : -1., xy.y>=0 ? 1. : -1.);
}
float wbPackNormal(float3 n) {
    float2 oct = n.xy / max(1e-7,dot(abs(n),1.));
    if (n.z < 0.) oct = wbFold(oct);
    uint2 code = (uint2)round(saturate(oct*.5+.5)*31.);
    return 1.+code.x+32*code.y;
}
float3 wbUnpackNormal(float value) {
    uint code = (uint)max(0.,value-1.);
    float2 oct = float2(code&31,code>>5)*(2./31.) - 1.;
    float3 n = float3(oct,1.-abs(oct.x)-abs(oct.y));
    if (n.z < 0.) n.xy = wbFold(n.xy);
    return normalize(n);
}

float3 wbBounce(float3 p, float3 normal, float3 ambient, float2 pixel) {
    float3 relative = p-u_camera.xyz;
    float d = length(relative);
    if (d >= 40. || u_flags.y < .5) return ambient;
    float3 n = normalize(normal);
    float2 coord = pixel * u_flags.zw;
    int2 center = (int2)floor(coord);
    float3 delta = 0;
    float total = 0;
    // Do not smear neighboring colors across a step or to the back of a wall.
    // Reject samples from a different plane, even when their depth is similar.
    [unroll] for (int y=-1;y<=1;++y) [unroll] for (int x=-1;x<=1;++x) {
        int2 cell = center+int2(x,y);
        float4 receiver = wbReceivers.Load(int3(cell,0));
        float3 offset = receiver.xyz-relative;
        float2 ds = float2(cell)+.5-coord;
        float w = saturate(1.-dot(ds,ds)*.225);
        w *= w * smoothstep(.76,.96,dot(wbUnpackNormal(receiver.w),n));
        w *= 1.-smoothstep(.03,.14,abs(dot(offset,n)));
        w *= 1.-smoothstep(.20,.95,dot(offset,offset));
        if (receiver.w > .5) {
            delta += w * wbIrradiance.Load(int3(cell,0)).xyz;
            total += w;
        }
    }
    return max(0.,ambient + delta/max(.3,total)*(1.-smoothstep(28.,40.,d)));
}
