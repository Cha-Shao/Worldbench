#include "Dx12Interop.h"
#include <QDebug>
#include <QCoreApplication>
#include <QLibrary>
#include <algorithm>
#include <bitset>
#include <cstring>
#include <map>
#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>
#include <d3d11_4.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

namespace wb {
namespace {
using Microsoft::WRL::ComPtr;
constexpr UINT Width = 512, Height = 288, Page = 65536, Pages = 512;
constexpr UINT FrameBytes = 2 * 1024 * 1024, ArenaBytes = Pages * Page;
constexpr DXGI_FORMAT Format = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr char Hlsl[] = R"(
cbuffer View : register(b0) { column_major float4x4 viewProjection; };
struct Varying { float4 pos : SV_Position; float3 color : COLOR; };
Varying vs(float3 pos : POSITION, float3 color : COLOR) {
    Varying result;
    result.pos = mul(viewProjection,float4(pos,1));
    result.color = color;
    return result;
}
float4 ps(Varying input) : SV_Target { return float4(saturate(input.color),1); }
)";

struct Failure { HRESULT hr; const char *op; };
void verify(HRESULT hr, const char *op) {
    if (FAILED(hr)) throw Failure{hr,op};
}
struct SharedHandle {
    HANDLE value = nullptr;
    ~SharedHandle() { if (value) CloseHandle(value); }
};

D3D12_RESOURCE_BARRIER transition(ID3D12Resource *resource, D3D12_RESOURCE_STATES from,
                                  D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER result{};
    result.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    result.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    return result;
}
} // namespace

struct Dx12Interop::Impl {
    QRhi *rhi;
    struct Engine {
        QLibrary library{QCoreApplication::applicationDirPath()+"/WorldbenchWicked.dll"};
        using Open = void *(*)(unsigned,unsigned,ID3D12CommandQueue **,ID3D12Resource **,HANDLE *,int *);
        using Close = void (*)(void *);
        Close close = nullptr;
        void *surface = nullptr;
        HANDLE shared = nullptr;
        ~Engine() { if (surface) close(surface); }
    };
    std::unique_ptr<Engine> engine;
    ComPtr<ID3D11Device5> consumer;
    ComPtr<ID3D11DeviceContext4> context;
    ComPtr<ID3D11Texture2D> imported;
    ComPtr<ID3D11Fence> readFence;
    std::unique_ptr<QRhiTexture> texture;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> commands;
    ComPtr<ID3D12Resource> target, depth, upload, geometry;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12DescriptorHeap> rtv, dsv;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    uint8_t *mapped = nullptr;
    // Odd values complete the producer draw. Even values complete the
    // consumer copy and release both the arena and the shared target.
    uint64_t submitted = 0;
    Stats stats;
    struct Range {
        UINT page, count, vertexBytes, indexBytes;
        std::weak_ptr<const ChunkMesh> mesh;
    };
    std::map<const ChunkMesh *, Range> resident;
    std::bitset<Pages> used;
    qint64 atlasKey = 0;

    // Approximate albedo at upload time. Far pages have their own UV space.
    // Never read back from the write-combined staging heap.
    void stage(uint8_t *dest, const ChunkMesh &mesh, const QImage *atlas) {
        const bool page = !mesh.surfaceColors.isNull();
        const QImage *image = page ? &mesh.surfaceColors : atlas;
        for (auto v : mesh.opaque) {
            if (image && !image->isNull() && v.u>=0.f && v.v>=0.f && v.u<=1.f && v.v<=1.f) {
                auto sample = [page](float uv, int size) {
                    int p = (std::min)(int(uv * size),size-1);
                    // Atlas vertices are at tile corners. Avoid the gutter.
                    return !page && size>=32 ? (std::min)((p/32)*32+16,size-1) : p;
                };
                const auto tint=image->pixelColor(sample(v.u,image->width()),sample(v.v,image->height()));
                v.r*=tint.redF();
                v.g*=tint.greenF();
                v.b*=tint.blueF();
            }
            const auto light=Vertex::incident(v.a);
            v.r*=1+light.x();
            v.g*=1+light.y();
            v.b*=1+light.z();
            std::memcpy(dest,&v,sizeof v);
            dest+=sizeof v;
        }
    }
    explicit Impl(QRhi *rhi) : rhi(rhi) {}
    ~Impl() {
        // An in-flight D3D12 command list does not retain its resources.
        // Wait during teardown only. Device removal also completes the event.
        if (submitted && fence && fence->GetCompletedValue() < submitted)
            fence->SetEventOnCompletion(submitted, nullptr);
        if (mapped) upload->Unmap(0, nullptr);
        qInfo() << "DX12 interop frames/copies/uploaded/reused/bytes/busy/skipped"
                << stats.frames << stats.copies << stats.uploads << stats.reuses
                << stats.uploadBytes << stats.busy << stats.dropped;
    }
    void initialize() {
        const auto *native = static_cast<const QRhiD3D11NativeHandles *>(rhi->nativeHandles());
        auto *qtDevice = static_cast<ID3D11Device *>(native->dev);
        if (!qtDevice) throw Failure{E_NOINTERFACE, "Qt device"};
        verify(qtDevice->QueryInterface(IID_PPV_ARGS(&consumer)), "D3D11.4");
        ComPtr<ID3D11DeviceContext> qtContext;
        qtDevice->GetImmediateContext(&qtContext);
        verify(qtContext.As(&context), "D3D11 context");
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> adapter;
        verify(consumer.As(&dxgi), "DXGI");
        verify(dxgi->GetAdapter(&adapter), "Qt adapter");
        if (qEnvironmentVariableIntValue("WB_DX12_INTEROP")==2) {
            engine=std::make_unique<Engine>();
            engine->library.setLoadHints(QLibrary::PreventUnloadHint);
            auto open=reinterpret_cast<Engine::Open>(engine->library.resolve("wbWickedOpen"));
            engine->close=reinterpret_cast<Engine::Close>(engine->library.resolve("wbWickedClose"));
            if (!open || !engine->close) throw Failure{E_NOINTERFACE,"Wicked surface library"};
            int rt=0;
            ID3D12CommandQueue *q=nullptr;
            ID3D12Resource *color=nullptr;
            engine->surface=open(Width,Height,&q,&color,&engine->shared,&rt);
            if (!engine->surface || !q || !color || !engine->shared) throw Failure{E_FAIL,"Wicked target"};
            queue=q;
            target=color;
            verify(queue->GetDevice(IID_PPV_ARGS(&device)),"Wicked D3D12 device");
            stats.wicked=true;
            stats.raytracing=rt!=0;
        } else {
            verify(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)), "D3D12 device");
        }
        DXGI_ADAPTER_DESC info{};
        verify(adapter->GetDesc(&info), "adapter description");
        const auto luid = device->GetAdapterLuid();
        if (luid.LowPart != info.AdapterLuid.LowPart || luid.HighPart != info.AdapterLuid.HighPart)
            throw Failure{E_FAIL,"adapter mismatch"};
        D3D12_COMMAND_QUEUE_DESC desc{};
        if (!queue) verify(device->CreateCommandQueue(&desc,IID_PPV_ARGS(&queue)), "graphics queue");
        verify(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)), "allocator");
        verify(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,
                                         IID_PPV_ARGS(&commands)), "list");
        verify(commands->Close(), "close list");
        verify(device->CreateFence(0,D3D12_FENCE_FLAG_SHARED,IID_PPV_ARGS(&fence)), "producer fence");
        SharedHandle sync;
        verify(device->CreateSharedHandle(fence.Get(),nullptr,GENERIC_ALL,nullptr,&sync.value), "share fence");
        verify(consumer->OpenSharedFence(sync.value,IID_PPV_ARGS(&readFence)), "consumer fence");
        createResources();
        createPipeline();
        D3D12_FEATURE_DATA_D3D12_OPTIONS5 options{};
        device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5,&options,sizeof(options));
        qInfo() << "DX12 shared target" << QString::fromWCharArray(info.Description)
                << "DXR tier" << int(options.RaytracingTier);
    }
    void createResources() {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC image{};
        image.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        image.Width = Width;
        image.Height = Height;
        image.DepthOrArraySize = image.MipLevels = 1;
        image.Format = Format;
        image.SampleDesc.Count = 1;
        image.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        SharedHandle handle;
        if (!engine) {
            verify(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_SHARED,&image,D3D12_RESOURCE_STATE_COMMON,
                                                   nullptr,IID_PPV_ARGS(&target)), "shared color");
            verify(device->CreateSharedHandle(target.Get(),nullptr,GENERIC_ALL,nullptr,&handle.value), "color handle");
        }
        verify(consumer->OpenSharedResource1(engine ? engine->shared : handle.value,
                                             IID_PPV_ARGS(&imported)), "import color");
        texture.reset(rhi->newTexture(QRhiTexture::RGBA8,{Width,Height},1,QRhiTexture::UsedAsTransferSource));
        if (!texture->create() || !texture->nativeTexture().object)
            throw Failure{E_FAIL,"QRhi color"};
        image.Format = DXGI_FORMAT_D32_FLOAT;
        image.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        D3D12_CLEAR_VALUE clear{};
        clear.Format = image.Format;
        clear.DepthStencil.Depth = 1.f;
        verify(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&image,D3D12_RESOURCE_STATE_DEPTH_WRITE,
                                               &clear,IID_PPV_ARGS(&depth)), "depth");
        D3D12_DESCRIPTOR_HEAP_DESC desc{};
        desc.NumDescriptors = 1;
        desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        verify(device->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&rtv)), "RTV heap");
        device->CreateRenderTargetView(target.Get(),nullptr,rtv->GetCPUDescriptorHandleForHeapStart());
        desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        verify(device->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&dsv)), "DSV heap");
        device->CreateDepthStencilView(depth.Get(),nullptr,dsv->GetCPUDescriptorHandleForHeapStart());
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = ArenaBytes;
        buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = buffer.SampleDesc.Count = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        verify(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&buffer,D3D12_RESOURCE_STATE_COMMON,
                                               nullptr,IID_PPV_ARGS(&geometry)), "geometry");
        heap.Type = D3D12_HEAP_TYPE_UPLOAD;
        buffer.Width = FrameBytes;
        verify(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&buffer,D3D12_RESOURCE_STATE_GENERIC_READ,
                                               nullptr,IID_PPV_ARGS(&upload)), "upload");
        D3D12_RANGE none{};
        verify(upload->Map(0,&none,reinterpret_cast<void **>(&mapped)), "map staging");
    }
    void createPipeline() {
        D3D12_ROOT_PARAMETER matrix{};
        matrix.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        matrix.Constants.Num32BitValues = 16;
        matrix.ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters = 1;
        desc.pParameters = &matrix;
        desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        ComPtr<ID3DBlob> signature, vs, ps;
        verify(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&signature,nullptr), "signature");
        verify(device->CreateRootSignature(0,signature->GetBufferPointer(),signature->GetBufferSize(),
                                           IID_PPV_ARGS(&root)), "root signature");
        verify(D3DCompile(Hlsl,sizeof(Hlsl)-1,nullptr,nullptr,nullptr,"vs","vs_5_0",0,0,&vs,nullptr), "VS");
        verify(D3DCompile(Hlsl,sizeof(Hlsl)-1,nullptr,nullptr,nullptr,"ps","ps_5_0",0,0,&ps,nullptr), "PS");
        const D3D12_INPUT_ELEMENT_DESC layout[] = {
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(Vertex,x),D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0},
            {"COLOR",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(Vertex,r),D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,0}};
        D3D12_GRAPHICS_PIPELINE_STATE_DESC state{};
        state.InputLayout = {layout,2};
        state.pRootSignature = root.Get();
        state.VS = {vs->GetBufferPointer(),vs->GetBufferSize()};
        state.PS = {ps->GetBufferPointer(),ps->GetBufferSize()};
        state.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        state.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        state.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        state.RasterizerState.DepthClipEnable = TRUE;
        state.DepthStencilState.DepthEnable = TRUE;
        state.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        state.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        state.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        state.SampleMask = UINT_MAX;
        state.SampleDesc.Count = state.NumRenderTargets = 1;
        state.RTVFormats[0] = Format;
        state.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        verify(device->CreateGraphicsPipelineState(&state,IID_PPV_ARGS(&pipeline)), "PSO");
    }
    // Only touch reusable GPU resources after the previous consumer copy.
    // Returning false drops the diagnostic update, never stalls Qt's frame.
    bool ready() {
        if (!submitted) return true;
        const uint64_t done = fence->GetCompletedValue();
        if (done == UINT64_MAX) throw Failure{DXGI_ERROR_DEVICE_REMOVED, "graphics fence"};
        if (done < submitted) return false;
        if (!(submitted & 1)) return true;
        auto *out = reinterpret_cast<ID3D11Texture2D *>(texture->nativeTexture().object);
        if (!out) throw Failure{E_FAIL,"lost QRhi texture"};
        verify(context->Wait(readFence.Get(),submitted),"consumer acquire");
        context->CopyResource(out,imported.Get());
        verify(context->Signal(readFence.Get(),submitted+1),"consumer release");
        context->Flush();
        ++submitted;
        ++stats.copies;
        return false;
    }
    void draw(std::span<const MeshPtr> visible, const QMatrix4x4 &camera, std::span<const Draw> draws, const QImage *atlas) {
        if (!ready()) {
            ++stats.busy;
            return;
        }
        verify(allocator->Reset(),"reset allocator");
        verify(commands->Reset(allocator.Get(),pipeline.Get()),"reset list");
        const qint64 currentKey=atlas ? atlas->cacheKey() : 0;
        if (atlasKey!=currentKey) {
            resident.clear();
            used.reset();
            stats.residentBytes=0;
            atlasKey=currentKey;
        }
        // Only mirror a bounded prefix of the visible draw set. Remove stale
        // entries before trying to reuse address keys from expired snapshots.
        const auto selected = visible.first((std::min)(visible.size(),size_t(Pages)));
        std::vector<const ChunkMesh *> keys;
        keys.reserve(selected.size());
        for (const auto &mesh : selected) if (mesh && !mesh->opaque.empty()) keys.push_back(mesh.get());
        std::sort(keys.begin(),keys.end(),std::less<const ChunkMesh *>{});
        std::erase_if(resident,[&](const auto &item) {
            const auto &[key,r] = item;
            if (!r.mesh.expired() && std::binary_search(keys.begin(),keys.end(),key,std::less<const ChunkMesh *>{}))
                return false;
            for (UINT j=0;j<r.count;++j) used.reset(r.page+j);
            stats.residentBytes-=r.vertexBytes+r.indexBytes;
            return true;
        });
        UINT cursor=0;
        stats.dropped+=visible.size()-selected.size();
        for (const auto &mesh : selected) {
            if (!mesh || mesh->opaque.empty()) continue;
            if (resident.contains(mesh.get())) {
                ++stats.reuses;
                continue;
            }
            const size_t vertexSize=mesh->opaque.size()*sizeof(Vertex);
            const size_t indexSize=mesh->opaqueIndices.size()*sizeof(uint32_t);
            if (vertexSize>FrameBytes || indexSize>FrameBytes || vertexSize+indexSize>FrameBytes-cursor) {
                ++stats.dropped;
                continue;
            }
            const UINT bytes=UINT(vertexSize+indexSize), pages=(bytes+Page-1)/Page;
            UINT run=0, page=0;
            for (;page<Pages;++page) {
                run=used.test(page) ? 0 : run+1;
                if (run==pages) break;
            }
            if (page>=Pages) {
                ++stats.dropped;
                continue;
            }
            page=page+1-pages;
            for (UINT j=0;j<pages;++j) used.set(page+j);
            resident.emplace(mesh.get(),Range{page,pages,UINT(vertexSize),UINT(indexSize),mesh});
            stage(mapped+cursor,*mesh,atlas);
            if (indexSize) std::memcpy(mapped+cursor+vertexSize,mesh->opaqueIndices.data(),indexSize);
            // Buffer promotion from COMMON to COPY_DEST is implicit. Submit
            // through a single direct command list so resources decay to COMMON.
            commands->CopyBufferRegion(geometry.Get(),page*Page,upload.Get(),cursor,bytes);
            cursor+=bytes;
            stats.uploadBytes+=bytes;
            stats.residentBytes+=bytes;
            ++stats.uploads;
        }
        if (cursor) {
            auto b=transition(geometry.Get(),D3D12_RESOURCE_STATE_COPY_DEST,
                              D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER|D3D12_RESOURCE_STATE_INDEX_BUFFER);
            commands->ResourceBarrier(1,&b);
        }
        auto begin=transition(target.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_RENDER_TARGET);
        commands->ResourceBarrier(1,&begin);
        const auto color=rtv->GetCPUDescriptorHandleForHeapStart();
        const auto z=dsv->GetCPUDescriptorHandleForHeapStart();
        commands->OMSetRenderTargets(1,&color,FALSE,&z);
        const float black[]={0,0,0,1};
        commands->ClearRenderTargetView(color,black,0,nullptr);
        commands->ClearDepthStencilView(z,D3D12_CLEAR_FLAG_DEPTH,1,0,0,nullptr);
        const D3D12_VIEWPORT vp{0,0,float(Width),float(Height),0,1};
        const D3D12_RECT rect{0,0,Width,Height};
        commands->RSSetViewports(1,&vp);
        commands->RSSetScissorRects(1,&rect);
        commands->SetGraphicsRootSignature(root.Get());
        const auto mvp=rhi->clipSpaceCorrMatrix()*camera;
        commands->SetGraphicsRoot32BitConstants(0,16,mvp.constData(),0);
        commands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        size_t remaining=4096;
        for (size_t i=0;i<selected.size() && remaining;++i) {
            const auto it=resident.find(selected[i].get());
            if (it==resident.end()) continue;
            const auto &r=it->second;
            const auto base=geometry->GetGPUVirtualAddress()+r.page*Page;
            const D3D12_VERTEX_BUFFER_VIEW vertices{base,r.vertexBytes,sizeof(Vertex)};
            commands->IASetVertexBuffers(0,1,&vertices);
            if (r.indexBytes) {
                const D3D12_INDEX_BUFFER_VIEW indices{base+r.vertexBytes,r.indexBytes,DXGI_FORMAT_R32_UINT};
                commands->IASetIndexBuffer(&indices);
            }
            auto submit=[&](const QMatrix4x4 &model) {
                const auto matrix=mvp*model;
                commands->SetGraphicsRoot32BitConstants(0,16,matrix.constData(),0);
                if (r.indexBytes) commands->DrawIndexedInstanced(r.indexBytes/4,1,0,0,0);
                else commands->DrawInstanced(r.vertexBytes/sizeof(Vertex),1,0,0);
                ++stats.instanceDraws;
                --remaining;
            };
            if (i>=draws.size()) submit(QMatrix4x4{});
            else if (draws[i].offsets.empty()) submit(draws[i].transform);
            else for (const auto &offset:draws[i].offsets) {
                if (!remaining) break;
                auto model=draws[i].transform;
                model.translate(offset[0],offset[1],offset[2]);
                submit(model);
            }
        }
        auto end=transition(target.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COMMON);
        commands->ResourceBarrier(1,&end);
        verify(commands->Close(),"close draw");
        ID3D12CommandList *lists[]={commands.Get()};
        queue->ExecuteCommandLists(1,lists);
        verify(queue->Signal(fence.Get(),submitted+1),"producer signal");
        ++submitted;
        ++stats.frames;
    }
};

Dx12Interop::Dx12Interop() {
    const auto mode=qEnvironmentVariableIntValue("WB_DX12_INTEROP");
    enabled=mode==1 || mode==2;
}
Dx12Interop::~Dx12Interop()=default;
bool Dx12Interop::available() const { return enabled && d!=nullptr; }
Dx12Interop::Stats Dx12Interop::stats() const { return d ? d->stats : Stats{}; }
QRhiTexture *Dx12Interop::output() const { return available() && d->stats.copies ? d->texture.get() : nullptr; }
void Dx12Interop::poll() {
    if (!available()) return;
    try { d->ready(); }
    catch (const Failure &e) {
        enabled=false;
        qWarning()<<"DX12 interop disabled"<<e.op<<Qt::hex<<unsigned(e.hr);
    }
}
void Dx12Interop::probe(QRhi *rhi, std::span<const MeshPtr> visible, const QMatrix4x4 &viewProjection,
                        std::span<const Draw> draws, const QImage *atlas) {
    if (!enabled || !rhi || rhi->backend()!=QRhi::D3D11) return;
    try {
        if (!d) {
            d=std::make_unique<Impl>(rhi);
            d->initialize();
        }
        if (rhi!=d->rhi) throw Failure{E_FAIL,"device changed"};
        d->draw(visible,viewProjection,draws,atlas);
    } catch (const Failure &e) {
        enabled=false;
        qWarning()<<"DX12 interop disabled"<<e.op<<Qt::hex<<unsigned(e.hr);
    } catch (const std::bad_alloc &) {
        enabled=false;
        qWarning()<<"DX12 interop disabled after allocation failure";
    }
}
} // namespace wb
