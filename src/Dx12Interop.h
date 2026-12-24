#pragma once
#include "core/Mesh.h"
#include <QMatrix4x4>
#include <memory>
#include <span>

class QRhi;
class QRhiTexture;

namespace wb {
// Render-thread diagnostic for a same-adapter D3D12 producer and Qt D3D11
// consumer. The editor keeps its authoritative scene and picking on Qt.
class Dx12Interop {
public:
    struct Stats {
        bool wicked = false, raytracing = false;
        uint64_t instanceDraws = 0;
        uint64_t frames = 0, copies = 0, uploadBytes = 0, residentBytes = 0;
        uint64_t uploads = 0, reuses = 0, dropped = 0, busy = 0;
    };
    Dx12Interop();
    ~Dx12Interop();
    Dx12Interop(const Dx12Interop &) = delete;
    Dx12Interop &operator=(const Dx12Interop &) = delete;

    struct Draw {
        QMatrix4x4 transform;
        std::span<const std::array<float,3>> offsets;
    };
    bool requested() const { return enabled; }
    void probe(QRhi *rhi, std::span<const MeshPtr> visible, const QMatrix4x4 &viewProjection,
               std::span<const Draw> draws = {}, const QImage *atlas = nullptr);
    // Polling never blocks or queues an extra draw.
    void poll();
    QRhiTexture *output() const;
    Stats stats() const;
    bool available() const;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
    bool enabled;
};
} // namespace wb
