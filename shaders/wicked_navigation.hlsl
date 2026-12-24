// Both backends use the navigation.frag projection, depth rejection and
// visibility tests. Only resource binding and submission differ.
#include "Navigation.generated.hlsl"
#define CLAMP_UV "addressU=TEXTURE_ADDRESS_CLAMP,addressV=TEXTURE_ADDRESS_CLAMP,addressW=TEXTURE_ADDRESS_CLAMP"
#define NAVIGATION_ROOT "RootConstants(num32BitConstants=24,b0)," \
    "DescriptorTable(SRV(t0,numDescriptors=2),visibility=SHADER_VISIBILITY_PIXEL)," \
    "StaticSampler(s0,filter=FILTER_MIN_MAG_MIP_POINT," CLAMP_UV ")," \
    "StaticSampler(s1,filter=FILTER_MIN_MAG_MIP_LINEAR," CLAMP_UV ")"

[RootSignature(NAVIGATION_ROOT)]
float4 NavigationVS(uint vertex : SV_VertexID) : SV_Position {
    return float4(vertex == 1 ? 3.0 : -1.0, vertex == 2 ? 3.0 : -1.0, 0.0, 1.0);
}

[RootSignature(NAVIGATION_ROOT)]
SPIRV_Cross_Output NavigationPS(SPIRV_Cross_Input stageInput) {
    return main(stageInput);
}
