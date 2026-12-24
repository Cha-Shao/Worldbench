// Optional Windows backend. Keep Wicked Engine's static CRT and its C++
// objects on this side of the DLL boundary. Qt only borrows native handles.
#include "wiGraphicsDevice_DX12.h"
#include "wiJobSystem.h"
#include <memory>
#include <mutex>

using namespace wi::graphics;
namespace {
std::mutex lifecycle;
unsigned liveSurfaces = 0;
struct Surface {
    Surface() { ++liveSurfaces; }
    std::unique_ptr<GraphicsDevice_DX12> device;
    Texture color;
    ~Surface() {
        if (device)
            device->WaitForGPU();
        if (color.shared_handle)
            CloseHandle(color.shared_handle);
        color = {};
        device.reset();
        // Even an uninitialized Wicked job system starts a wake thread in
        // ShutDown(). Do this while thread creation is still legal, before
        // the static destructor runs under the Windows loader lock.
        if (--liveSurfaces == 0)
            wi::jobsystem::ShutDown();
    }
};
bool makeColor(Surface &s, unsigned width, unsigned height) {
    auto &gpu = *s.device;
    Texture next;
    TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.format = Format::R8G8B8A8_UNORM;
    desc.bind_flags = BindFlag::RENDER_TARGET;
    desc.misc_flags = ResourceMiscFlag::SHARED;
    desc.layout = ResourceState::UNDEFINED;
    desc.clear.color[3] = 1.f;
    if (!gpu.CreateTexture(&desc, nullptr, &next) || !next.shared_handle)
        return false;
    if (s.color.shared_handle)
        CloseHandle(s.color.shared_handle);
    s.color = std::move(next);
    return true;
}
} // namespace

// The host checks the consumer fence before releasing the previous target.
// Keep the same device, queue and all uploaded assets between resizes.
extern "C" __declspec(dllexport) int wbWickedResize(void *surface, unsigned width, unsigned height,
                                                  ID3D12Resource **target, HANDLE *shared) {
    if (!surface || !target || !shared || !width || !height || width > 4096 || height > 4096)
        return 0;
    std::lock_guard<std::mutex> guard(lifecycle);
    auto &s = *static_cast<Surface *>(surface);
    if (!makeColor(s, width, height))
        return 0;
    *target = s.device->GetTextureInternalResource(&s.color);
    *shared = s.color.shared_handle;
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
    if (!makeColor(*output, width, height))
        return nullptr;
    *queue = gpu.GetGraphicsCommandQueue();
    *target = gpu.GetTextureInternalResource(&output->color);
    *handle = output->color.shared_handle;
    *raytracing = gpu.CheckCapability(GraphicsDeviceCapability::RAYTRACING);
    return output.release();
}

extern "C" __declspec(dllexport) void wbWickedClose(void *output) {
    std::lock_guard<std::mutex> guard(lifecycle);
    delete static_cast<Surface *>(output);
}
