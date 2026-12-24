#include "Dx12Interop.h"
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QThread>
#include <algorithm>
#include <array>
#include <cstdio>
#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>
#include <stdexcept>

using namespace wb;

static void check(bool ok,const char *message) {
    if (!ok) throw std::runtime_error(message);
}
static MeshPtr triangle(float center,float r,float g,float b,bool indexed,float z=0.f) {
    auto mesh=std::make_shared<ChunkMesh>();
    for (const auto p : {QPointF(-.4,-.5),QPointF(0,.5),QPointF(.4,-.5)})
        mesh->opaque.push_back({center+float(p.x()),float(p.y()),z,0,0,1,r,g,b,1,0,0});
    if (indexed) mesh->opaqueIndices={0,1,2};
    return mesh;
}
static QImage readback(QRhi *rhi,QRhiTexture *texture) {
    check(texture!=nullptr,"missing consumer texture");
    QRhiCommandBuffer *cb=nullptr;
    QRhiReadbackResult result;
    check(rhi->beginOffscreenFrame(&cb)==QRhi::FrameOpSuccess,"begin QRhi readback");
    auto *updates=rhi->nextResourceUpdateBatch();
    updates->readBackTexture(QRhiReadbackDescription(texture),&result);
    cb->resourceUpdate(updates);
    check(rhi->endOffscreenFrame()==QRhi::FrameOpSuccess,"end QRhi readback");
    check(result.data.size()==512*288*4,"wrong QRhi byte count");
    return QImage(reinterpret_cast<const uchar *>(result.data.constData()),512,288,QImage::Format_RGBA8888).copy();
}
int main(int argc,char **argv) {
    QGuiApplication app(argc,argv);
    try {
        QRhiD3D11InitParams init;
        std::unique_ptr<QRhi> qt(QRhi::create(QRhi::D3D11,&init));
        check(qt!=nullptr,"Qt D3D11 unavailable");
        std::array<MeshPtr,3> visible{triangle(-.5,1,0,0,false),triangle(.5,0,1,0,true),
                                     triangle(.5,1,1,0,false,.25f)};
        QMatrix4x4 view;
        qunsetenv("WB_DX12_INTEROP");
        Dx12Interop disabled;
        disabled.probe(qt.get(),visible,view);
        check(!disabled.available() && !disabled.output(),"disabled path created graphics resources");
        const bool wicked=app.arguments().contains("--wicked");
        qputenv("WB_DX12_INTEROP",wicked ? "2" : "1");
        Dx12Interop bridge;
        std::vector<double> cpu;
        std::vector<Dx12Interop::Draw> draws;
        QImage atlas;
        auto frame=[&] {
            QElapsedTimer timer;
            timer.start();
            const auto submitted=bridge.stats().frames;
            while (bridge.stats().frames==submitted && timer.elapsed()<5000) {
                QElapsedTimer call;
                call.start();
                bridge.probe(qt.get(),visible,view,draws,&atlas);
                const auto us=double(call.nsecsElapsed())/1000.;
                check(bridge.available(),"D3D12 bridge unavailable");
                if (bridge.stats().frames!=submitted) cpu.push_back(us);
                else QThread::yieldCurrentThread();
            }
            while (bridge.stats().copies==submitted && timer.elapsed()<5000) {
                bridge.poll();
                QThread::yieldCurrentThread();
            }
            check(bridge.stats().copies==submitted+1,"shared fence timeout");
        };
        frame();
        check(bridge.stats().wicked==wicked,"wrong producer");
        std::fprintf(stderr,"Wicked device %d, DXR support %d\n",int(wicked),int(bridge.stats().raytracing));
        const auto first=readback(qt.get(),bridge.output());
        check(first.pixelColor(128,144)==Qt::red && first.pixelColor(384,144)==Qt::green,
              "incorrect geometry, color, or occlusion");
        const auto initial=bridge.stats().uploadBytes;
        frame();
        check(bridge.stats().uploadBytes==initial,"unchanged frame reuploaded geometry");
        visible[0]=triangle(-.5,0,0,1,false);
        frame();
        const auto edit=readback(qt.get(),bridge.output());
        check(edit.pixelColor(128,144)==Qt::blue && edit.pixelColor(384,144)==Qt::green,
              "incremental upload missed an edit");
        check(bridge.stats().uploadBytes==initial+3*sizeof(Vertex),"unchanged neighbour reuploaded");
        visible[1].reset();
        frame();
        check(readback(qt.get(),bridge.output()).pixelColor(384,144)==Qt::yellow,
              "removed mesh still occludes background");
        for(int i=0;i<180;++i) {
            view.setToIdentity();
            view.translate(.001f*i,0,0);
            if (!(i%10)) visible[0]=triangle(-.5,0,0,1,false);
            frame();
        }
        std::sort(cpu.begin(),cpu.end());
        const auto s=bridge.stats();
        check(s.uploads==22 && s.frames==184 && s.copies==184,"unexpected transfer count");
        std::fprintf(stderr,"D3D12-D3D11 QRhi shared texture passed, %llu frames, %llu uploads, %llu reused, "
                    "%llu bytes, CPU submission p50 %.2f us p95 %.2f us\n",
                    s.frames,s.uploads,s.reuses,s.uploadBytes,cpu[cpu.size()/2],cpu[cpu.size()*95/100]);
        view.setToIdentity();
        visible={triangle(0,1,1,1,true),nullptr,nullptr};
        const std::array<std::array<float,3>,2> offsets{{{0,0,0},{1,0,0}}};
        draws.resize(1);
        draws[0].transform.translate(-.5f,0,0);
        draws[0].offsets=offsets;
        atlas=QImage(32,32,QImage::Format_RGBA8888);
        for (auto color:{Qt::cyan,Qt::magenta}) {
            atlas.fill(color);
            frame();
            const auto image=readback(qt.get(),bridge.output());
            check(image.pixelColor(128,144)==color && image.pixelColor(384,144)==color &&
                  image.pixelColor(256,144)!=color,"bad transform, instance offsets or atlas replacement");
        }
        check(bridge.stats().instanceDraws==s.instanceDraws+4,"instance count mismatch");
        if (wicked) {
            Dx12Interop second;
            second.probe(qt.get(),visible,view,draws,&atlas);
            check(second.available() && second.stats().wicked,"second Wicked viewport failed");
        }
        return 0;
    } catch (const std::exception &e) {
        std::fprintf(stderr,"FAIL %s\n",e.what());
        return 1;
    }
}
