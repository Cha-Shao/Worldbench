// The first parameter is also the push-constant slot expected by Wicked's
// DX12 vertex shader command signatures. All samples use physical pixels.
#define COMPOSE_ROOT "RootConstants(num32BitConstants=2, b0), DescriptorTable(SRV(t0), visibility=SHADER_VISIBILITY_PIXEL)"
cbuffer Bounds : register(b0) { int2 lastPixel; }
Texture2D<float4> source : register(t0);

[RootSignature(COMPOSE_ROOT)]
float4 ComposeVS(uint vertex : SV_VertexID) : SV_Position {
    return float4(vertex == 1 ? 3.0 : -1.0, vertex == 2 ? 3.0 : -1.0, 0.0, 1.0);
}

float3 pixel(int2 p) {
    return source.Load(int3(clamp(p, int2(0, 0), lastPixel), 0)).rgb;
}

float contrast(float3 delta) {
    // Detect edges between colours of similar brightness too.
    return dot(abs(delta), float3(0.30, 0.55, 0.15));
}

[RootSignature(COMPOSE_ROOT)]
float4 ComposePS(float4 position : SV_Position) : SV_Target {
    int2 p = int2(position.xy);
    float4 center = source.Load(int3(p, 0));
    float3 left = pixel(p + int2(-1, 0)), right = pixel(p + int2(1, 0));
    float3 up = pixel(p + int2(0, -1)), down = pixel(p + int2(0, 1));
    // Require an edge in both axes. A flat surface, straight grid line,
    // single-pixel highlight or checkerboard keeps its exact texels.
    float edge = min(contrast(right - left), contrast(down - up));
    [branch] if (edge < 0.07)
        return center;

    int dx = contrast(left - center.rgb) > contrast(right - center.rgb) ? -1 : 1;
    int dy = contrast(up - center.rgb) > contrast(down - center.rgb) ? -1 : 1;
    float3 acrossX = dx < 0 ? left : right;
    float3 acrossY = dy < 0 ? up : down;
    // A staircase continues along at least one tangent. Reject isolated
    // square corners and unrelated texture variations across the edge.
    int2 tangent = int2(dx, -dy);
    float mismatch = max(contrast(acrossX - acrossY),
                         min(contrast(pixel(p + tangent) - center.rgb),
                             contrast(pixel(p - tangent) - center.rgb)));
    float coverage = 0.22 * smoothstep(0.07, 0.24, edge) * saturate(1.0 - 2.0 * mismatch / edge);
    return float4(lerp(center.rgb, (acrossX + acrossY) * 0.5, coverage), center.a);
}
