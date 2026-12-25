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
    float fresnel;
    float transmission;
    float emission;
    bool blended;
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

WbHit wbMaterial(uint id, uint geometry, uint prim, float2 bary, float lod) {
    uint4 m = wbMetadata[id];
    uint slot = m.x & 65535;
    // A mixed BLAS contains opaque geometry first. An all-glass
    // BLAS starts directly at its blended triangle list, with m.w == 0.
    bool blended = geometry != 0 || m.w == 0;
    uint page = blended ? 0 : m.x >> 16;
    float3 weights = float3(1.0 - bary.x - bary.y, bary);
    float4 color = 0;
    float2 uv = 0;
    float3 N = 0, local = 0;
    [unroll] for (uint i = 0; i < 3; ++i) {
        uint k = prim * 3 + i;
        uint vertex = m.w + k;
        // A blended primitive can outnumber the opaque index stream by
        // thousands of triangles. Never speculate an opaque index load here.
        [branch] if (!blended) vertex = min(wbIndex(m, k), m.w-1);
        uint offset = vertex * 48;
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
    hit.blended = blended;
    hit.fresnel = 0.;
    hit.transmission = 0.;
    hit.color = texel.rgb * color.rgb;
    float emission = saturate(page ? (1.-texel.a)*1.25 : abs(color.a)-1.);
    if (!page && abs(color.a-2.25)<.01)
        emission=.035+.95*smoothstep(.22,.78,texel.r)*smoothstep(.055,.32,texel.g);
    hit.emission = blended ? 0. : emission;
    hit.normal = N;
    hit.light = local + emission * 1.45;
    hit.opacity = page ? 1. : texel.a * saturate(abs(color.a)) - (color.a < 0 ? .35 : .05);
    if (blended) {
        // Negative glass/ice tags are not cutouts or emission. Match
        // voxel_surface.glsl, including clear texels that still reflect.
        bool ice = abs(color.a + 2.) < .1;
        bool glass = abs(color.a + 3.) < .1;
        bool plain = uv.x < 0. || all(uv * u_renderData.z < 32.);
        hit.fresnel = ice ? .02 : glass ? .04 : 0.;
        hit.transmission = ice ? .68 : 1.;
        hit.opacity = texel.a * (ice ? .68 : glass ? (plain ? .20 : .54) : saturate(color.a));
        hit.light = 0.;
    }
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

// Shadow and diffuse queries retain binary alpha-tested cutouts, but
// never treat the separate blended stream as an opaque blocker.
bool wbOccludes(uint id, uint geometry, uint prim, float2 bary) {
    if (geometry != 0 || wbMetadata[id].w == 0) return false;
    return wbMaterial(id, 0, prim, bary, 0.).opacity >= 0.;
}

#define WB_PROCEED(q) while (q.Proceed()) { \
    if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && \
        wbOccludes(q.CandidateInstanceID(), q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), \
                   q.CandidateTriangleBarycentrics())) q.CommitNonOpaqueTriangleHit(); \
}

float wbLightRay(float3 p, float3 n, float3 ray, float limit) {
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    q.TraceRayInline(wbScene, RAY_FLAG_NONE, 1, wbRay(p,n,ray,limit));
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

// Refine the baked local term only. Solar light, environment, diffuse
// probes and self-emission have independent visibility. Bound traversal
// even when dozens of nearby lights overlap a receiver.
float3 wbLocalShadow(float3 p, float3 normal, float3 baked) {
    if (u_lightCount.w < .5 || max(baked.r,max(baked.g,baked.b)) < .008) return baked;
    float3 rel = p-u_camera.xyz;
    float eye2 = dot(rel,rel);
    if (eye2 >= 72.*72.) return baked;
    float3 n = normalize(normal);
    uint singles = uint(u_lightCount.z);
    uint mask = (1u << min(24u,uint(u_lightCount.x)))-1u;
    float3 weights = 0;
    float2 best = 0;
    uint2 ids = 0;
    float third = 0;
    [loop] while (mask) {
        uint i = firstbitlow(mask);
        mask &= mask-1;
        float3 v = u_lamps[i].xyz-p;
        float d2 = dot(v,v);
        float front = dot(n,v);
        if (front <= .01 || d2 > 324.) continue;
        uint rgb = uint(u_lamps[i].w);
        float3 flux = float3(rgb&255,(rgb>>8)&255,rgb>>16)/127.;
        float power = max(flux.r,max(flux.g,flux.b));
        float reach = 18.*min(1.,power);
        if (d2 >= reach*reach) continue;
        float fade = 1. - d2/(reach*reach);
        float3 energy = flux * (power*fade*fade*(.58+.42*front*rsqrt(max(.01,d2)))/(1.+.013*d2));
        // Merged pools still contribute to the energy budget. They must
        // not be extinguished by a shadow from a nearby single lamp.
        weights += energy;
        if (!(singles & (1u << i))) continue;
        float score = max(energy.r,max(energy.g,energy.b));
        if (score > best.x) {
            third=best.y;
            best=float2(score,best.x);
            ids=uint2(i,ids.x);
        } else if (score > best.y) {
            third=best.y;
            best.y=score;
            ids.y=i;
        } else third=max(third,score);
    }
    if (best.x < .01) return baked;
    float3 blocked=0;
    [unroll] for (uint j=0;j<2;++j) {
        if (best[j] <= .006) continue;
        float share = smoothstep(0.,.18*best[j],best[j]-third);
        // Subpixel contributions in dense fields do not warrant a ray.
        float importance = best[j]*share/max(.04,max(weights.r,max(weights.g,weights.b)));
        share *= smoothstep(.05,.12,importance);
        if (share <= 0.) continue;
        float4 source = u_lamps[ids[j]];
        float3 v = source.xyz-p;
        float dist = length(v);
        float3 direction = v / max(dist,.001);
        // Stop immediately before the near face of the emitting voxel.
        float3 a = abs(direction);
        float limit = dist - .505 / max(a.x,max(a.y,a.z));
        if (limit <= .005) continue;
        float visible = wbLightRay(p,n,direction,limit);
        uint rgb = uint(source.w);
        float3 color = float3(rgb&255,(rgb>>8)&255,rgb>>16);
        color /= max(1.,max(color.r,max(color.g,color.b)));
        // Cross-fade at the budget boundary rather than changing which
        // side of a pillar is dark at a nearest-light tie.
        blocked += color * (best[j]*share*(1.-visible));
    }
    float fade = 1.-smoothstep(48.*48.,72.*72.,eye2);
    float3 shadow = saturate(blocked/max(weights,.04));
    // Retain an indirect floor. Never add direct light to an unlit surface.
    return baked * (1.-.84*fade*shadow);
}

float3 wbShadeHit(WbHit hit, float3 p, float3 N, float3 ray, float t) {
    if (u_sunColor.w < .5)
        return hit.color * (.52 + .48 * saturate(dot(N,normalize(float3(-.45,.85,.3)))) + .5 * hit.light);
    float3 ambient = lerp(u_groundColor.rgb, u_skyColor.rgb, N.y*.5+.5) * u_skyColor.w;
    float direct = saturate(dot(N,u_sunDirection.xyz)) * u_sunDirection.w;
    if (direct > 0 && u_effects.x > .5)
        direct *= wbLightRay(p + ray*t, N, u_sunDirection.xyz, 76.);
    return hit.color * (ambient + u_sunColor.rgb*direct + hit.light);
}

float3 wbRadiance(float3 p, float3 n, float3 ray, float radius, bool reflection, out float t) {
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    q.TraceRayInline(wbScene, RAY_FLAG_NONE, 1, wbRay(p,n,ray,radius));
    WB_PROCEED(q)
    t = radius;
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return 0;
    t = q.CommittedRayT();
    float lod = reflection ? clamp(log2(max(1., t*.09)),0.,3.) : 3.;
    WbHit hit = wbMaterial(q.CommittedInstanceID(), q.CommittedGeometryIndex(),
                           q.CommittedPrimitiveIndex(), q.CommittedTriangleBarycentrics(), lod);
    float3 N = mul(hit.normal,(float3x3)q.CommittedWorldToObject3x4());
    N = dot(N,N) < 1e-8 ? -ray : normalize(N);
    if (dot(N,ray) > 0) N = -N;
    return wbShadeHit(hit,p,N,ray,t);
}

float3 wbDisplay(float3 light) {
    if (u_sunColor.w < .5) return light;
    light *= u_groundColor.w;
    return light / (1. + .35 * light);
}

// Secondary highlights terminate at the environment. The transmitted
// portion leaves parallel to the original ray with a refractive offset.
float3 wbDistantLight(float3 ray) {
    float3 horizon = u_sunColor.w < .5 ? float3(1.1,1.2,1.3) : u_horizonColor.rgb;
    float3 sky = u_sunColor.w < .5 ? float3(.46,.69,.95) : u_skyColor.rgb;
    float3 ground = u_sunColor.w < .5 ? float3(.20,.26,.32) : u_groundColor.rgb;
    float3 color = lerp(horizon, ray.y > 0 ? sky : ground, sqrt(abs(ray.y)));
    if (u_sunColor.w > .5 && u_envFlags.x < .5) color = float3(.06,.08,.11);
    return wbDisplay(color);
}

float4 wbReflect(float3 p, float3 normal, float3 ray, float3 sky) {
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
    if (d >= 112.) return float4(sky,0.);
#ifdef WB_WATER_PASS
    float scatterDistance = 0.;
#else
    float scatterDistance = 96.;
#endif
    ray = normalize(ray);
    RayDesc r = wbRay(p,normalize(normal),ray,96.);
    float3 sum = 0.;
    float through = 1.;
    float3 background = sky;
    // Nearest hit order is essential: DXR candidates are unordered. Trace
    // at most two entering interfaces, then look only for a solid backing.
    [loop] for (uint layer = 0; layer < 3; ++layer) {
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
        q.TraceRayInline(wbScene, RAY_FLAG_NONE, layer < 2 ? 2 : 1, r);
        while (q.Proceed()) {
            if (q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE) continue;
            WbHit candidate = wbMaterial(q.CandidateInstanceID(), q.CandidateGeometryIndex(),
                                         q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), 0.);
            if (candidate.blended) {
                if (layer >= 2) continue;
                if (candidate.fresnel > 0.) {
                    float3 localRay = q.CandidateObjectRayDirection();
                    if (dot(candidate.normal,localRay) >= 0.) continue;
                } else if (candidate.opacity < .05) continue;
            } else if (candidate.opacity < 0.) continue;
            q.CommitNonOpaqueTriangleHit();
        }
        if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) break;
        float t = q.CommittedRayT();
        scatterDistance = t;
        float lod = clamp(log2(max(1.,t*.09)),0.,3.);
        WbHit hit = wbMaterial(q.CommittedInstanceID(), q.CommittedGeometryIndex(),
                               q.CommittedPrimitiveIndex(), q.CommittedTriangleBarycentrics(), lod);
        float3 N = mul(hit.normal,(float3x3)q.CommittedWorldToObject3x4());
        N = dot(N,N) < 1e-8 ? -ray : normalize(N);
        if (dot(N,ray) > 0) N = -N;
        float3 radiance = wbShadeHit(hit,r.Origin,N,ray,t);
        float3 color = wbDisplay(radiance);
#ifndef WB_WATER_PASS
        // Keep bright reflected sources in HDR until the dielectric
        // Fresnel blend. Compressing lava like a diffuse wall first loses
        // nearly all of its contribution at normal incidence.
        float3 source = hit.color * hit.emission;
        color += source * (u_sunColor.w > .5 ? 4.5 * u_groundColor.w : 2.);
#endif
        float weight = 1. - smoothstep(76.,96.,t);
        if (!hit.blended) {
            background = lerp(background,color,weight);
            break;
        }
        float f = 0.;
        if (hit.fresnel > 0.) {
            f = hit.fresnel + (1.-hit.fresnel)*pow(1.-saturate(-dot(N,ray)),5.);
            f += hit.transmission * f * (1.-f)/(1.+f);
        }
        float body = (1.-f)*hit.opacity;
        sum += through * weight * (body * color + f * wbDistantLight(reflect(ray,N)));
        through *= 1. - weight * (body + f);
#ifdef WB_WATER_PASS
        // The planar fallback already contains the same glass. A ray
        // through a pane that misses all solids must not count it twice.
        if (layer == 0) background = lerp(sky,wbDistantLight(ray),weight);
#endif
        // Approximate a parallel slab. Snell bending at entry and exit
        // restores the direction with a lateral shift. Reuse the next
        // layer query, without skipping geometry directly behind the pane.
        if (hit.fresnel > 0. && t < 32.) {
            float cosine = saturate(-dot(N,ray));
            float3 inside = refract(ray,N,hit.transmission < .9 ? .763 : .667);
            float fade = smoothstep(.12,.5,cosine)*(1.-smoothstep(20.,32.,t));
            float3 lateral = inside/max(.25,-dot(N,inside))-ray/max(.12,cosine);
            r.Origin += lateral * (fade*min(1.,.45/max(.001,length(lateral))));
        }
        r.TMin = t + .001;
        if (through < .005 || r.TMin >= r.TMax) break;
    }
    return float4(lerp(sum + through * background,sky,smoothstep(80.,112.,d)),scatterDistance);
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
