#include "GpuPerlin.h"
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <mutex>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

namespace {
using Microsoft::WRL::ComPtr;
constexpr char shader[] = R"(
cbuffer Params : register(b0) {
    int2 origin;
    uint2 size;
    float2 stepSize;
    float frequency, lacunarity;
    float persistence;
    uint seed, octaves, cellField;
    float jitter;
    uint metric;
    uint2 padding;
};
RWStructuredBuffer<float> outputField : register(u0);
float grad(int2 cell, float2 delta, uint key) {
    uint h = asuint(cell.x)*0x8da6b343u ^ asuint(cell.y)*0xd8163841u ^ key;
    h ^= h>>16; h *= 0x7feb352du; h ^= h>>15; h *= 0x846ca68bu; h ^= h>>16;
    uint i = h & 7u;
    float gx = i==2 || i==6 ? 0 : (i>=3 && i<=5 ? -1 : 1);
    float gy = i==0 || i==4 ? 0 : (i>4 ? -1 : 1);
    return dot(delta,float2(gx,gy))*((i&1u) ? .70710678118 : 1);
}
float perlin(float2 p, uint key) {
    int2 c=int2(floor(p));
    float2 f=frac(p);
    float2 t=f*f*f*(f*(f*6-15)+10);
    float a=lerp(grad(c,f,key),grad(c+int2(1,0),f-float2(1,0),key),t.x);
    float b=lerp(grad(c+int2(0,1),f-float2(0,1),key),grad(c+int2(1,1),f-1,key),t.x);
    return saturate(.5+.70710678118*lerp(a,b,t.y));
}
float hashCell(int2 p,uint key) {
    uint h=asuint(p.x)*0x8da6b343u ^ asuint(p.y)*0xd8163841u ^ key;
    h^=h>>16;h*=0x7feb352du;h^=h>>15;h*=0x846ca68bu;h^=h>>16;
    return float(h)*(1.0/4294967296.0);
}
float cellNoise(float2 p,uint key) {
    float first=100,second=100;
    int2 center=int2(floor(p));
    [loop] for(int z=-2;z<=2;++z) {
        [loop] for(int x=-2;x<=2;++x) {
            int2 b=center+int2(x,z);
            float2 delta=abs(float2(b)+.5+(float2(hashCell(b,key),hashCell(b,key+443))-.5)*jitter-p);
            float d=metric==1?delta.x+delta.y:metric==2?max(delta.x,delta.y):length(delta);
            second=min(second,max(first,d));
            first=min(first,d);
        }
    }
    return cellField==1?first:cellField==2?second:second-first;
}
[numthreads(16,16,1)]
void main(uint3 id : SV_DispatchThreadID) {
    if(any(id.xy>=size)) return;
    float2 p=float2(origin+int2(id.xy))*stepSize;
    float gain=1,total=0,sum=0,f=frequency;
    for(uint i=0;i<octaves;i++){
        sum+=gain*(cellField==0?perlin(p*f,seed+i*7919u):cellNoise(p*f,seed+i*7919u));
        total+=gain;
        gain*=persistence;
        f*=lacunarity;
    }
    outputField[id.y*size.x+id.x]=sum/total;
}
)";
struct Device {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11ComputeShader> kernel;
    ComPtr<ID3D11Buffer> constants, output, staging;
    ComPtr<ID3D11UnorderedAccessView> view;
    UINT capacity = 0;
    Device() {
        const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        if (FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,&level,1,
                                     D3D11_SDK_VERSION,&device,nullptr,&context))) return;
        ComPtr<ID3DBlob> code;
        if (FAILED(D3DCompile(shader,sizeof(shader)-1,nullptr,nullptr,nullptr,"main","cs_5_0",
                              D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,nullptr))) return;
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth=64;
        cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        if (FAILED(device->CreateBuffer(&cb,nullptr,&constants))) return;
        device->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&kernel);
    }
    bool resize(UINT count) {
        if (count<=capacity) return true;
        capacity=0;
        view.Reset(); output.Reset(); staging.Reset();
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth=count*4;
        desc.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
        desc.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        desc.StructureByteStride=4;
        if (FAILED(device->CreateBuffer(&desc,nullptr,&output))) return false;
        D3D11_UNORDERED_ACCESS_VIEW_DESC uav{};
        uav.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
        uav.Buffer.NumElements=count;
        if (FAILED(device->CreateUnorderedAccessView(output.Get(),&uav,&view))) return false;
        desc.Usage=D3D11_USAGE_STAGING;
        desc.BindFlags=desc.MiscFlags=desc.StructureByteStride=0;
        desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        if (FAILED(device->CreateBuffer(&desc,nullptr,&staging))) return false;
        capacity=count;
        return true;
    }
    bool run(const wb::PerlinStrip &s,float *dst,float jitter,uint32_t metric,uint32_t field) {
        const UINT count=UINT(s.width*s.rows);
        if (!kernel || !resize(count)) return false;
        struct Params {
            wb::PerlinStrip strip;
            uint32_t field;
            float jitter;
            uint32_t metric,padding[2];
        } args{s,field,jitter,metric,{}};
        static_assert(sizeof(args)==64);
        context->UpdateSubresource(constants.Get(),0,nullptr,&args,0,0);
        context->CSSetConstantBuffers(0,1,constants.GetAddressOf());
        context->CSSetShader(kernel.Get(),nullptr,0);
        context->CSSetUnorderedAccessViews(0,1,view.GetAddressOf(),nullptr);
        context->Dispatch((s.width+15)/16,(s.rows+15)/16,1);
        ID3D11UnorderedAccessView *none=nullptr;
        context->CSSetUnorderedAccessViews(0,1,&none,nullptr);
        const D3D11_BOX range{0,0,0,count*4,1,1};
        context->CopySubresourceRegion(staging.Get(),0,0,0,0,output.Get(),0,&range);
        D3D11_MAPPED_SUBRESOURCE map{};
        if (FAILED(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&map))) {
            kernel.Reset();
            return false;
        }
        std::memcpy(dst,map.pData,count*4);
        context->Unmap(staging.Get(),0);
        return true;
    }
};
} // namespace
#endif

static bool fieldStrip(const wb::PerlinStrip &s,float *result,float jitter,int metric,int field) {
#ifdef _WIN32
    if (!result || s.width<=0 || s.rows<=0 || int64_t(s.width)*s.rows>1048576 ||
        !s.octaves || s.octaves>10 || !std::isfinite(s.frequency) || s.frequency<=0 ||
        s.width>16384 || s.rows>16384 || std::getenv("WORLDBENCH_CPU_ONLY")) return false;
    // One private compute context, independent of the Qt viewport's device.
    static std::mutex mutex;
    std::lock_guard lock(mutex);
    static Device gpu;
    return gpu.run(s,result,jitter,uint32_t(metric),uint32_t(field));
#else
    return false;
#endif
}

bool wb::computePerlin(const PerlinStrip &s,float *result) {
    return fieldStrip(s,result,0,0,0);
}
bool wb::computeVoronoi(const PerlinStrip &s,float jitter,int metric,int field,float *result) {
    if(!std::isfinite(jitter)||jitter<0||jitter>1||metric<0||metric>2||field<0||field>2)return false;
    return fieldStrip(s,result,jitter,metric,field+1);
}
