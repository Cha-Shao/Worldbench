// Optional Windows backend. Keep Wicked Engine's static CRT and its C++
// objects on this side of the DLL boundary. Qt only borrows native handles.
#include "wiGraphicsDevice_DX12.h"
#include "wiJobSystem.h"
#include "wiRenderPath.h"
#include "ComposeVS.h"
#include "ComposePS.h"
#include "NavigationVS.h"
#include "NavigationPS.h"
#include <memory>
#include <mutex>

using namespace wi::graphics;
namespace {
std::mutex lifecycle;
unsigned liveSurfaces = 0;

// In this DX12 backend SWAPCHAIN maps to PRESENT == COMMON. UNDEFINED
// would request a DiscardResource and destroy the voxel pass on entry.
static_assert(D3D12_RESOURCE_STATE_PRESENT == D3D12_RESOURCE_STATE_COMMON);
constexpr ResourceState handoff = ResourceState::SWAPCHAIN;
constexpr Format colorFormat = Format::R8G8B8A8_UNORM;

struct ViewportPath final : wi::RenderPath {
    explicit ViewportPath(GraphicsDevice_DX12 &device) : gpu(device) {}
    GraphicsDevice_DX12 &gpu;
    Texture input, output, scene;
    Shader vs, ps, navVs, navPs;
    PipelineState pipeline, navigation;
    // A borrowed native list carries the voxel-specific draws, upload barriers
    // and inline ray queries. All command recording and submission is synchronous
    // on the render thread. No host pointer is retained between calls.
    ID3D12CommandList *world = nullptr;
    const float *post = nullptr;
    mutable bool recorded = false;
    bool antialias = false;

    ~ViewportPath() override {
        if (output.shared_handle)
            CloseHandle(output.shared_handle);
    }

    bool createPipeline() {
        if (!gpu.CreateShader(ShaderStage::VS, wbComposeVS, sizeof(wbComposeVS), &vs, "ComposeVS") ||
            !gpu.CreateShader(ShaderStage::PS, wbComposePS, sizeof(wbComposePS), &ps, "ComposePS"))
            return false;
        PipelineStateDesc desc;
        desc.vs = &vs;
        desc.ps = &ps;
        RenderPassInfo pass;
        pass.rt_count = 1;
        pass.rt_formats[0] = colorFormat;
        if (!gpu.CreatePipelineState(&desc, &pipeline, &pass) ||
            !gpu.CreateShader(ShaderStage::VS, wbNavigationVS, sizeof(wbNavigationVS), &navVs, "NavigationVS") ||
            !gpu.CreateShader(ShaderStage::PS, wbNavigationPS, sizeof(wbNavigationPS), &navPs, "NavigationPS"))
            return false;
        desc.vs = &navVs;
        desc.ps = &navPs;
        return gpu.CreatePipelineState(&desc, &navigation, &pass);
    }

    bool resize(unsigned w, unsigned h) {
        Texture nextInput, nextOutput;
        TextureDesc desc;
        desc.width = w;
        desc.height = h;
        desc.format = colorFormat;
        desc.layout = handoff;
        desc.clear.color[0] = 32.f / 255;
        desc.clear.color[1] = 44.f / 255;
        desc.clear.color[2] = 59.f / 255;
        desc.clear.color[3] = 1.f;
        desc.bind_flags = BindFlag::RENDER_TARGET | BindFlag::SHADER_RESOURCE;
        if (!gpu.CreateTexture(&desc, nullptr, &nextInput) || !gpu.GetTextureInternalResource(&nextInput))
            return false;
        desc.bind_flags = BindFlag::RENDER_TARGET;
        desc.misc_flags = ResourceMiscFlag::SHARED;
        if (!gpu.CreateTexture(&desc, nullptr, &nextOutput) || !nextOutput.shared_handle) {
            if (nextOutput.shared_handle)
                CloseHandle(nextOutput.shared_handle);
            return false;
        }
        // Publish both targets together after the old consumer fence has passed.
        if (output.shared_handle)
            CloseHandle(output.shared_handle);
        scene = {};
        input = std::move(nextInput);
        output = std::move(nextOutput);
        init(w, h);
        return true;
    }

    ID3D12Resource *linearScene() {
        if (!scene.IsValid()) {
            TextureDesc desc;
            desc.width = width;
            desc.height = height;
            desc.layout = handoff;
            desc.format = Format::R16G16B16A16_FLOAT;
            desc.bind_flags = BindFlag::RENDER_TARGET | BindFlag::SHADER_RESOURCE;
            desc.clear.color[0] = 32.f / 255;
            desc.clear.color[1] = 44.f / 255;
            desc.clear.color[2] = 59.f / 255;
            if (!gpu.CreateTexture(&desc, nullptr, &scene)) return nullptr;
        }
        return gpu.GetTextureInternalResource(&scene);
    }

    void Render() const override {
        gpu.GetGraphicsCommandQueue()->ExecuteCommandLists(1, &world);
        recorded = true;
        if (!post) return;
        const auto cmd = gpu.BeginCommandList(QUEUE_GRAPHICS);
        if (!cmd.IsValid()) {
            recorded = false;
            return;
        }
        const auto before = GPUBarrier::Image(&scene, handoff, ResourceState::SHADER_RESOURCE);
        const auto after = GPUBarrier::Image(&scene, ResourceState::SHADER_RESOURCE, handoff);
        gpu.Barrier(&before, 1, cmd);
        const auto pass = RenderPassImage::RenderTarget(&input, RenderPassImage::LoadOp::DONTCARE,
                                                        RenderPassImage::StoreOp::STORE, handoff, handoff);
        gpu.RenderPassBegin(&pass, 1, cmd);
        Viewport viewport;
        viewport.width = float(width);
        viewport.height = float(height);
        gpu.BindViewports(1, &viewport, cmd);
        gpu.BindPipelineState(&navigation, cmd);
        gpu.BindResource(&scene, 0, cmd);
        gpu.BindResource(&scene, 1, cmd);
        gpu.PushConstants(post, 24 * sizeof(float), cmd);
        gpu.Draw(3, 0, cmd);
        gpu.RenderPassEnd(cmd);
        gpu.Barrier(&after, 1, cmd);
    }

    void Compose(CommandList cmd) const override {
        if (!antialias) {
            const GPUBarrier before[] = {GPUBarrier::Image(&input, handoff, ResourceState::COPY_SRC),
                                         GPUBarrier::Image(&output, handoff, ResourceState::COPY_DST)};
            const GPUBarrier after[] = {GPUBarrier::Image(&input, ResourceState::COPY_SRC, handoff),
                                        GPUBarrier::Image(&output, ResourceState::COPY_DST, handoff)};
            gpu.Barrier(before, 2, cmd);
            gpu.CopyResource(&output, &input, cmd);
            gpu.Barrier(after, 2, cmd);
            return;
        }
        const GPUBarrier before = GPUBarrier::Image(&input, handoff, ResourceState::SHADER_RESOURCE);
        const GPUBarrier after = GPUBarrier::Image(&input, ResourceState::SHADER_RESOURCE, handoff);
        gpu.Barrier(&before, 1, cmd);
        const auto pass = RenderPassImage::RenderTarget(&output, RenderPassImage::LoadOp::DONTCARE,
                                                        RenderPassImage::StoreOp::STORE, handoff, handoff);
        gpu.RenderPassBegin(&pass, 1, cmd);
        Viewport viewport;
        viewport.width = float(width);
        viewport.height = float(height);
        gpu.BindViewports(1, &viewport, cmd);
        gpu.BindPipelineState(&pipeline, cmd);
        gpu.BindResource(&input, 0, cmd);
        const uint32_t lastPixel[] = {width - 1, height - 1};
        gpu.PushConstants(lastPixel, sizeof(lastPixel), cmd);
        gpu.Draw(3, 0, cmd);
        gpu.RenderPassEnd(cmd);
        gpu.Barrier(&after, 1, cmd);
    }
};

struct Surface {
    Surface() { ++liveSurfaces; }
    std::unique_ptr<GraphicsDevice_DX12> device;
    std::unique_ptr<ViewportPath> path;
    Microsoft::WRL::ComPtr<ID3D12Device> native;
    ~Surface() {
        // Wicked defers resource destruction. The DX12 device destructor
        // drains the queues before releasing its allocation handler.
        path.reset();
        native.Reset();
        device.reset();
        // Even an uninitialized Wicked job system starts a wake thread in
        // ShutDown(). Do this while thread creation is still legal, before
        // the static destructor runs under the Windows loader lock.
        if (--liveSurfaces == 0)
            wi::jobsystem::ShutDown();
    }
};
} // namespace

// The host checks the consumer fence before releasing the previous target.
// Keep the same device, queue and all uploaded assets between resizes.
extern "C" __declspec(dllexport) int wbWickedResize(void *surface, unsigned width, unsigned height,
                                                  ID3D12Resource **target, HANDLE *shared) {
    if (!surface || !target || !shared || !width || !height || width > 4096 || height > 4096)
        return 0;
    std::lock_guard<std::mutex> guard(lifecycle);
    auto &s = *static_cast<Surface *>(surface);
    if (!s.path->resize(width, height))
        return 0;
    *target = s.device->GetTextureInternalResource(&s.path->input);
    *shared = s.path->output.shared_handle;
    return *target != nullptr;
}

extern "C" __declspec(dllexport) void *wbWickedOpen(unsigned width, unsigned height,
                                                    ID3D12CommandQueue **queue, ID3D12Resource **target,
                                                    HANDLE *handle, int *raytracing) {
    if (!width || !height || width > 4096 || height > 4096 || !queue || !target || !handle || !raytracing)
        return nullptr;
    *queue = nullptr;
    *target = nullptr;
    *handle = nullptr;
    *raytracing = 0;
    std::lock_guard<std::mutex> guard(lifecycle);
    // A DLL must not join the engine's asynchronous file writer from
    // DllMain on process detach. The host owns diagnostics for this probe.
    wi::backlog::SetLogLevel(
        static_cast<wi::backlog::LogLevel>(static_cast<int>(wi::backlog::LogLevel::Error) + 1));
    auto output = std::make_unique<Surface>();
    output->device = std::make_unique<GraphicsDevice_DX12>();
    auto &gpu = *output->device;
    auto *graphicsQueue = gpu.GetGraphicsCommandQueue();
    if (!graphicsQueue || FAILED(graphicsQueue->GetDevice(IID_PPV_ARGS(&output->native))))
        return nullptr;
    output->path = std::make_unique<ViewportPath>(gpu);
    if (!output->path->createPipeline() || !output->path->resize(width, height))
        return nullptr;
    *queue = graphicsQueue;
    *target = gpu.GetTextureInternalResource(&output->path->input);
    *handle = output->path->output.shared_handle;
    *raytracing = gpu.CheckCapability(GraphicsDeviceCapability::RAYTRACING);
    return output.release();
}

extern "C" __declspec(dllexport) ID3D12Resource *wbWickedScene(void *surface) {
    return surface ? static_cast<Surface *>(surface)->path->linearScene() : nullptr;
}

// The producer fence on this queue covers the scene, post and composition.
// Streaming frames execute only their uploads. They must never expose partial
// geometry or use another camera's depth buffer.
extern "C" __declspec(dllexport) int wbWickedRender(void *surface, ID3D12CommandList *world,
                                                   const float *post, int antialias, int staging) {
    if (!surface || !world) return 0;
    auto &s = *static_cast<Surface *>(surface);
    auto &path = *s.path;
    if (FAILED(s.native->GetDeviceRemovedReason()) || (post && !path.scene.IsValid())) return 0;
    path.world = world;
    path.post = post;
    path.antialias = antialias != 0;
    path.Render();
    path.world = nullptr;
    path.post = nullptr;
    if (!path.recorded) return 0;
    if (!staging) {
        const auto cmd = s.device->BeginCommandList(QUEUE_GRAPHICS);
        if (!cmd.IsValid()) return 0;
        path.Compose(cmd);
        s.device->SubmitCommandLists();
    }
    return SUCCEEDED(s.native->GetDeviceRemovedReason()) ? 1 : 0;
}

extern "C" __declspec(dllexport) void wbWickedClose(void *output) {
    std::lock_guard<std::mutex> guard(lifecycle);
    delete static_cast<Surface *>(output);
}
