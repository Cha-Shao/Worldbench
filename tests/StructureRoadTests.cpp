#include "core/World.h"
#include "core/Project.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <iostream>
#include <stdexcept>

using namespace wb;
namespace {
int checks = 0;
void check(bool ok, const char *why) {
    ++checks;
    if (!ok) throw std::runtime_error(why);
}
void build(World &w) {
    QString error;
    if (!w.rebuildCreation(error)) throw std::runtime_error(error.toStdString());
}
StructureAsset fixture(const QString &id, const QString &block) {
    StructureAsset a;
    a.id = a.name = id;
    a.width = a.height = a.depth = 1;
    a.category = "open";
    a.blocks.push_back({0,0,0,block});
    return a;
}
RoadNode node(const QString &id, int x, int z) {
    RoadNode n;
    n.id = n.name = id;
    n.network = "network";
    n.position = {float(x), 12.f, float(z)};
    n.common.blend="normal";
    n.common.widthOverflow=0;
    n.common.assets = {{"stone",1.}};
    return n;
}
void checkGrade(const std::vector<QVector3D> &line) {
    check(!line.empty(),"missing road");
    for (size_t i=1;i<line.size();++i) {
        const auto d=line[i]-line[i-1];
        check(std::abs(d.y())<=1 && std::max(std::abs(d.x()),std::abs(d.z()))==1,
              "one connected voxel step at no more than 45 degrees");
    }
}
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    try {
        auto w=World::create({128,42,-60,12,0,true});
        auto &s=w.creation;
        s.assets={fixture("stone","minecraft:stone"),fixture("sand","minecraft:sand")};
        s.roadNodes={node("a",-40,0),node("b",40,0)};
        s.roadEdges={{"edge","a","b"}};
        auto all=[&](RoadSettings style) {for(auto &n:s.roadNodes) n.common=style;};
        auto style=s.roadNodes.front().common;
        build(w);
        check(w.generated->objects.size()==81 && w.generated->roadSamples.value("edge").size()==81,
              "flat road at one sample per block");
        check(w.block(-16,13,0)==Stone && w.block(16,13,0)==Stone,"road crosses chunk boundaries");
        auto unchanged=w.generated;
        QString error;
        check(!w.rebuildCreation(error,[](int n,const QString &){return n<18;}) && w.generated==unchanged,
              "cancelled generation keeps the previous scene");
        style.density=.25;
        all(style); build(w);
        check(w.generated->objects.size()==21 && w.block(1,13,0)==Air,"quarter density preserves gaps");
        s.roadNodes.push_back(node("branch",40,8));
        s.roadEdges.push_back({"secondary","b","branch"});
        all(style); build(w);
        check(w.generated->objects.size()==23,"junction has only one structure");
        s.roadNodes.pop_back(); s.roadEdges.pop_back();
        style.density=1;
        style.assets={{"sand",1.},{"stone",5.}};
        all(style); build(w);
        int sand=0;
        for (auto &obj:w.generated->objects) sand+=obj.placement.assetId=="sand";
        check(sand>0 && sand<35,"weighted structures change their frequency");
        const auto first=saveCreation(s);
        const auto ground=w.generated;
        build(w);
        for(const auto &[k,b]:ground->cells) check(w.generated->cells.at(k)==b,"deterministic replay");
        CreationState copy;
        check(loadCreation(first,copy,error) && copy.roadNodes==s.roadNodes && copy.roadEdges==s.roadEdges,
              "network settings and links round trip");
        QTemporaryDir dir;
        check(dir.isValid(),"temp folder");
        auto path=dir.filePath("road.wbench");
        World reopened;
        check(saveProject(path,w,error) && loadProject(path,reopened,error) &&
              reopened.creation.roadNodes==s.roadNodes && reopened.generated->roadLines==ground->roadLines,
              "project save and reopen reproduces route");
        s.roadEdges.push_back({"other","b","a"});
        check(!validateCreation(s,error),"duplicate connection rejected");
        s.roadEdges.pop_back();
        auto bad=style.toJson();
        bad["density"]=0;
        RoadSettings rejected;
        check(!RoadSettings::fromJson(bad,rejected,error),"zero density rejected");
        style.assets={{"stone",1.}};
        style.bend=100.;
        all(style); build(w);
        auto curved=w.generated->roadLines.value("edge");
        checkGrade(curved);
        check(std::any_of(curved.begin(),curved.end(),[](auto v){return v.z()!=0;}),"seeded curve");
        style.seed=227;
        all(style); build(w);
        check(curved!=w.generated->roadLines.value("edge"),"new seed changes curve");
        style.bend=0;
        all(style);
        for (int z=-5;z<=5;++z) w.heights.set(w.column(0,z),30);
        build(w);
        const auto detour=w.generated->roadLines.value("edge");
        checkGrade(detour);
        check(std::any_of(detour.begin(),detour.end(),[](auto v){return v.x()==0 && std::abs(v.z())>5;}),
              "detour around cliff");
        for (int z=-64;z<64;++z) w.heights.set(w.column(0,z),30);
        build(w);
        check(!w.generated->diagnostics.isEmpty() && w.generated->objects.empty(),"no vertical road through cliff");
        for (int z=-64;z<64;++z) w.heights.set(w.column(0,z),12);
        s.roadNodes[0].followTerrain=false;
        s.roadNodes[0].position.setY(20);
        auto &asset=s.assets[0];
        asset.category="closed";
        asset.width=3;asset.height=2;
        asset.pivot={1,0,0};
        asset.blocks.push_back({1,0,0,"minecraft:stone"});
        asset.blocks.push_back({2,0,0,"minecraft:stone"});
        asset.blocks.push_back({1,1,0,"minecraft:stone"});
        build(w);
        checkGrade(w.generated->roadLines.value("edge"));
        check(w.height(-40,-1)==20 && w.height(-40,1)==20 && w.height(-40,2)==12 &&
              w.block(-40,21,0)==Stone && w.block(-40,22,0)==Stone,"raised pad matches transformed footprint");
        s.roadNodes[1].followTerrain=false;
        s.roadNodes[1].position.setY(20);
        build(w);
        check(w.height(0,-1)==20 && w.height(0,0)==20 && w.height(0,1)==20 &&
              w.block(0,21,0)==Stone,"raising both endpoints lifts the whole route");
        const auto originalCells=w.generated->cells;
        style.widthOverflow=4;
        all(style);build(w);
        check(w.height(0,2)>w.height(0,4) && w.height(0,4)>12 && w.height(0,6)==12 &&
              w.height(0,2)<=20 && w.generated->cells==originalCells,"smooth shoulders do not widen the structure");
        check(w.height(0,2)==w.height(0,-2) && w.height(0,3)==17,"symmetric shoulder profile");
        const auto single=w.generated->heights;
        auto left=s.roadNodes[0],right=s.roadNodes[1];
        left.id="left-copy";right.id="right-copy";
        s.roadNodes.push_back(left);s.roadNodes.push_back(right);
        s.roadEdges.push_back({"duplicate","left-copy","right-copy"});
        build(w);
        check(w.generated->heights==single,"overlapping road fills do not accumulate");
        s.roadEdges.pop_back();s.roadNodes.pop_back();s.roadNodes.pop_back();
        auto legacy=style.toJson();
        legacy.remove("widthOverflow");
        RoadSettings loaded;
        check(RoadSettings::fromJson(legacy,loaded,error) && loaded.blend=="normal" && !loaded.widthOverflow,
              "legacy footprint preserved");
        legacy["widthOverflow"]=2.5;
        check(!RoadSettings::fromJson(legacy,loaded,error),"reject fractional overflow");
        s.roadNodes[0].followTerrain=s.roadNodes[1].followTerrain=true;
        style.blend="intersect";
        all(style); build(w);
        check(w.block(-40,12,1)==Stone && w.block(-40,13,0)==Air,"intersection clips upper layer");
        style.blend="difference";
        all(style); build(w);
        check(w.block(-40,12,1)==Air && w.block(-40,11,0)!=Air && w.generated->objects.empty() &&
              !w.generated->surfaceHoles.empty(),"difference cuts only overlapping blocks");
        for(auto &n:s.roadNodes) {n.followTerrain=false; n.position.setY(11);}
        build(w);
        check(w.block(0,11,0)==Air && w.block(0,12,0)==Air && w.block(0,12,1)!=Air,
              "embedded difference cuts only the authored solid shape");
        for(auto &n:s.roadNodes) n.followTerrain=true;
        s.roadNodes[1].individual=true;
        s.roadNodes[1].settings.blend="normal";
        s.roadNodes[1].settings.assets={{"sand",1.}};
        build(w);
        check(w.block(-24,12,0)==Air && w.palette[w.block(24,13,0)].name=="minecraft:sand",
              "node settings override inherited road on its side");
        Command brush;
        brush.heightArea=QRect(-10,-1,3,2);
        check(creationAffectedByTerrain(w,brush),"sculpt touches road dependencies");
        s.roadEdges.clear();
        build(w);
        check(w.generated->objects.empty() && w.generated->roadLines.empty() &&
              w.block(-40,12,1)!=Air && w.block(24,13,0)==Air,"removal reverses road cuts and fills");
        auto large=World::create({8192,42,-60,12,0,true});
        large.creation.assets={fixture("stone","minecraft:stone")};
        for (int z=0;z<32;++z) {
            for (int x=0;x<128;++x) {
                const auto id=QString("n%1-%2").arg(z).arg(x);
                if(x)large.creation.roadEdges.push_back({"e-"+id,large.creation.roadNodes.back().id,id});
                auto n=node(id,x*4,z*4);
                n.common.density=.5;
                large.creation.roadNodes.push_back(n);
            }
        }
        QElapsedTimer timer;
        timer.start();build(large);
        check(large.generated->objects.size()==32*255,"8K sparse generation with 4096 nodes");
        std::cout<<"8K 4096 nodes 4064 links "<<timer.elapsed()<<" ms, "<<checks<<" checks passed"<<std::endl;
        return 0;
    } catch(const std::exception &e) {
        std::cerr<<"FAIL road check "<<checks<<": "<<e.what()<<std::endl;
        return 1;
    }
}
