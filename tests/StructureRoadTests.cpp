#include "core/World.h"
#include "core/Project.h"
#include "core/TerrainSurface.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QStandardPaths>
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
World snowyRoad(int side) {
    auto w=World::create({side,42,-60,12,0,true});
    auto &s=w.creation;
    s.assets={fixture("stone","minecraft:stone")};
    s.roadNodes={node("a",-24,0),node("b",24,0)};
    s.roadEdges={{"edge","a","b"}};
    for(auto &n:s.roadNodes) {
        n.followTerrain=false;
        n.position.setY(20);
        n.common.widthOverflow=5;
    }
    PcgGraph g;
    g.id="snow";
    g.surfaceMaterial=true;
    g.nodes={{"snow","output_surface",{{"block","minecraft:snow_block"},
                                       {"under","minecraft:sand"},{"depth",3}}}};
    s.graphs.push_back(g);
    PcgVolume v;
    v.id="snow-volume";
    v.graphId=g.id;
    v.min={float(w.originX),-63,float(w.originZ)};
    v.max={float(w.originX+side),319,float(w.originZ+side)};
    v.transition=0;
    s.volumes.push_back(v);
    build(w);
    return w;
}
void checkSnow(const World &w) {
    const auto snow=w.block(0,12,12);
    check(w.palette[snow].name=="minecraft:snow_block","snow graph covers the surrounding plain");
    const auto bank=w.height(0,2);
    check(bank>12 && w.block(0,bank,2)==snow,"raised shoulder uses the new surface material");
    check(w.block(0,bank-1,2)==Sand && w.block(0,bank-2,2)==Sand,
          "raised shoulder includes the painted subsurface");
    check(w.block(0,20,0)==snow && w.block(0,21,0)==Stone,"lifted pad supports the road structure");
    check(w.blockAtHeight(0,bank,2,bank)==snow,"far sampling and exact voxels agree on the bank");
    auto colors=surfaceMaterials(w);
    colors.colors.at(snow)={1,1,1,1};
    colors.colors.at(Grass)={0,1,0,1};
    colors.colors.at(Stone)={.5f,.5f,.5f,1};
    const FarTile tile{QRect(-16,-16,32,32),32,{}};
    const auto mesh=buildSurfaceMesh(w,tile,colors,1);
    check(mesh && (mesh->surfaceColors.width()==1 ? mesh->surfaceColors.pixelColor(0,0) :
                     mesh->surfaceColors.pixelColor(17,19))==QColor(Qt::white),
          "far terrain paint page retains snow on the shoulder");
    const auto moving=buildInteractiveSurfaceMesh(w,tile,colors,2,nullptr,2);
    check(moving && std::any_of(moving->opaque.begin(),moving->opaque.end(),[&](const Vertex &v) {
        return v.x==.5f && v.z==2.5f && v.y==bank+1 && v.r==1 && v.g==1 && v.b==1;
    }),"moving preview agrees on road height and color");
}
void compareCold(const World &edited) {
    auto fresh=edited;
    fresh.generated.reset();
    build(fresh);
    const auto &a=*edited.generated,&b=*fresh.generated;
    check(a.cells==b.cells && a.geometryCells==b.geometryCells && a.heights==b.heights &&
          a.roadLines==b.roadLines && a.roadSamples==b.roadSamples && a.caveAir==b.caveAir &&
          a.surfaceHoles==b.surfaceHoles &&
          a.scatterPoints==b.scatterPoints && a.objectCells==b.objectCells &&
          a.paint.size()==b.paint.size() && a.reservationWitnesses==b.reservationWitnesses &&
          a.objects.size()==b.objects.size(),"incremental road, material and scatter agree with a fresh world");
    for (const auto &[id,tile]:a.paint) {
        const auto &other=*b.paint.at(id);
        check(tile->heads==other.heads && tile->layers==other.layers && tile->biomes==other.biomes,
              "all material and biome layers agree with cold generation");
    }
}
void checkRoadEditing(int side) {
    auto w=snowyRoad(side);
    auto &s=w.creation;
    QString error;
    const int border=side/2;
    s.assets.push_back(fixture("sprout","minecraft:birch_planks"));
    PcgGraph trees;
    trees.id="trees";
    trees.nodes={{"forest","output_scatter",{{"assetId","sprout"},{"density",1.},{"spacing",5}}}};
    s.graphs.push_back(trees);
    auto v=s.volumes.front();
    v.id="forest-area";
    v.graphId=trees.id;
    s.volumes.push_back(v);
    auto &surface=s.graphs.front();
    surface.nodes.push_back({"grade","slope",{}});
    surface.nodes.push_back({"bank","output_surface",{{"block","minecraft:gravel"},{"depth",1}}});
    surface.connections.push_back({"grade","value","bank","value"});
    s.waterNodes={{"source","source",{9,12,-32},5,2},{"outlet","outlet",{9,12,32},5,2}};
    s.waterEdges={{"stream","source","outlet","river",0}};
    if (side==512) {
        StructureAsset cellar;
        cellar.id=cellar.name="cellar";
        cellar.placement="cave";
        cellar.width=cellar.height=cellar.depth=3;
        for (int y=0;y<3;++y) for(int z=0;z<3;++z) for(int x=0;x<3;++x)
            if (x!=1 || y!=1 || z!=1) cellar.blocks.push_back({x,y,z,"minecraft:stone"});
        s.assets.insert(s.assets.begin()+1,cellar);
        CaveMarker marker;
        marker.id="cellar-inside";
        marker.assetId=cellar.id;
        marker.kind="interior";
        marker.position=marker.end={1,1,1};
        s.caveMarkers.push_back(marker);
        PcgGraph g;
        g.id="cellars";
        g.nodes={{"scatter","output_scatter",{{"assetId",cellar.id},{"density",1.},{"spacing",31}}}};
        s.graphs.push_back(g);
        v.id="cellars-area";
        v.graphId=g.id;
        s.volumes.insert(s.volumes.begin(),v);
    }
    build(w);
    check(side!=512 || !w.generated->caveAir.empty(),"mixed scatter includes a sealed hollow structure");
    const auto witness=std::find_if(w.generated->scatterPoints.begin(),w.generated->scatterPoints.end(),
        [](const auto &p){return p.x()<-104 && p.z()<-104;});
    check(witness!=w.generated->scatterPoints.end(),"find a distant tree for a manual structure");
    AssetPreset manual;
    manual.assetId="stone";
    manual.id="reservation";
    manual.position=*witness;
    s.presets.push_back(manual);
    build(w);
    check(!w.generated->reservationWitnesses.empty(),"manual structure reserves a former scatter point");
    const auto water=w.generated->channels;
    check(water && water->layer && water->top.contains(w.column(9,0)),"river intersects the road");
    const int bed=water->surface.at(w.column(9,0)).bed;
    check(w.height(9,0)==bed && w.block(9,bed+1,0)==Water && w.block(9,21,0)==Stone,
          "raised road leaves the flowing channel beneath it");
    check(w.palette[w.block(0,w.height(0,2),2)].name=="minecraft:gravel" &&
          w.palette[w.block(0,12,12)].name=="minecraft:snow_block",
          "slope mask follows both sides of a raised bank");
    const auto old=s;
    s.roadNodes.back().position.setZ(13);
    const auto hint=roadEditArea(old,s);
    check(hint.contains(-24,0) && hint.contains(24,13) && !hint.contains(border-1,border-1),
          "conservative hint covers old and new routes only");
    const auto previous=w.generated;
    check(!w.rebuildCreation(error,[](int progress,const QString &){return progress<18;},false,false,hint)
          && w.generated==previous,"cancelled road edit never publishes a partial cached layer");
    error.clear();
    check(w.rebuildCreation(error,{},false,false,hint) && w.generated->channels==water &&
          w.generated->evaluatedSurfaceColumns<uint64_t(side)*side/2 &&
          w.generated->reusedScatterObjects>100,"local road edit reuses water, paint and unaffected scatter");
    compareCold(w);
    auto before=s;
    s.assets.front().blocks.clear();
    s.assets.front().blocks.push_back({0,0,0,"minecraft:sand"});
    check(w.rebuildCreation(error,{},false,false,roadEditArea(before,s)) &&
          w.generated->channels==water && w.block(-24,21,0)==Sand,
          "road structure edit regenerates its voxels over pristine water");
    compareCold(w);
    before=s;
    for (auto &n:s.roadNodes) n.common.blend="intersect";
    check(w.rebuildCreation(error,{},false,false,roadEditArea(before,s)) &&
          w.block(-24,20,0)==Sand,"intersection remains above the paint layer");
    compareCold(w);
    before=s;
    for (auto &n:s.roadNodes) n.common.blend="difference";
    check(w.rebuildCreation(error,{},false,false,roadEditArea(before,s)) &&
          w.block(-24,20,0)==Air && !w.generated->surfaceHoles.empty(),"soil never refills road cuts");
    compareCold(w);
    before=s;
    s.roadEdges.clear();
    check(w.rebuildCreation(error,{},false,false,roadEditArea(before,s)) &&
          w.generated->roadLines.isEmpty() && w.height(-24,0)==12,"deleting the last edge restores ground");
    compareCold(w);
    s=old;
    build(w);
    auto invalidate=[&](auto change,const char *label) {
        auto copy=w;
        change(copy);
        check(copy.rebuildCreation(error,{},false,false,QRect(-60,-60,120,120)) &&
              copy.generated->channels!=w.generated->channels,label);
        compareCold(copy);
    };
    invalidate([](World &v){v.heights.set(v.column(9,0),14);},"height edit invalidates water pages");
    invalidate([](World &v){v.setAssets(std::make_shared<AssetLibrary>());},"asset pack invalidates water pages");
    invalidate([](World &v){for(auto &n:v.creation.waterNodes)n.lava=true;},"fluid change invalidates water pages");
    invalidate([](World &v){
        TerrainInstance hill;
        hill.id="rise";hill.width=hill.depth=16;hill.low=12;hill.high=15;hill.x=4;hill.z=3;
        auto data=std::make_shared<HeightmapData>();
        data->width=data->depth=2;data->values={65535,65535,65535,65535};
        hill.image=data;
        v.heights.instances.push_back(hill);
    },"terrain change invalidates water pages");
    auto mixed=old;
    mixed.roadNodes.front().position.setZ(4);
    mixed.volumes.front().seed++;
    check(roadEditArea(old,mixed).isEmpty(),"mixed graph and road edits use full regeneration");
    mixed=old;
    mixed.assets.back().blocks.push_back({0,0,0,"minecraft:stone"});
    mixed.roadNodes.back().position.setZ(4);
    check(roadEditArea(old,mixed).isEmpty(),"a changed scatter asset cannot replay its previous winners");
    auto transformed=old;
    transformed.assets.front().pivot.setX(-120);
    transformed.assets.front().defaultScale.setX(-3);
    const auto expanded=roadEditArea(transformed,old);
    check(expanded.contains(-24,365),"old off-center mirrored scale and overflow are included");
}
void checkFixedGrade() {
    auto w=World::create({128,42,-60,12,0,true});
    auto &s=w.creation;
    s.assets={fixture("stone","minecraft:stone")};
    s.roadNodes={node("a",-32,0),node("b",32,9)};
    s.roadEdges={{"edge","a","b"}};
    for (auto &n:s.roadNodes) n.followTerrain=false;
    s.roadNodes.front().position.setY(234);
    s.roadNodes.back().position.setY(237);
    for (int z=-64;z<64;++z)
        for (int x=-64;x<64;++x) w.heights.set(w.column(x,z),x<0?226:170);
    build(w);
    const auto line=w.generated->roadLines.value("edge");
    checkGrade(line);
    check(line.front()==s.roadNodes.front().position && line.back()==s.roadNodes.back().position &&
          w.height(0,5)>=234,"fixed raised endpoints span a steep drop with a supported grade");
    for(int z=-64;z<64;++z) w.heights.set(w.column(0,z),275);
    build(w);
    check(w.generated->roadLines.isEmpty(),"raised fallback cannot cross an impassable ridge");
}
void checkSavedRoad() {
    QTemporaryDir dir;
    check(dir.isValid(),"road paint cache fixture");
    auto w=snowyRoad(512);
    w.creation.graphs.front().name=dir.path().section('/',-1);
    const auto path=dir.filePath("snow.wbench");
    QString error;
    World cold,warm;
    check(saveProject(path,w,error) && loadProject(path,cold,error) && loadProject(path,warm,error),
          "reopen a painted road with and without disk cache");
    check(cold.generated->evaluatedSurfaceColumns==512*512 && warm.generated->evaluatedSurfaceColumns==0,
          "road paint cache is reused only after rebuilding once");
    checkSnow(cold);
    checkSnow(warm);
}
void checkSculptedDetour() {
    auto w=snowyRoad(256);
    for (auto &n:w.creation.roadNodes) n.followTerrain=true;
    w.creation.assets.push_back(fixture("tree","minecraft:birch_planks"));
    w.creation.graphs.front().nodes.push_back(
        {"scatter","output_scatter",{{"assetId","tree"},{"spacing",2},{"density",1.}}});
    build(w);
    const auto original=w.generated;
    const QRect narrow(0,-9,1,19);
    QString error;
    for (int h:{42,12}) {
        for (int z=narrow.top();z<=narrow.bottom();++z) w.heights.set(w.column(0,z),h);
        check(w.rebuildCreation(error,{},false,false,narrow) &&
              (w.generated->roadLines==original->roadLines)==(h==12) &&
              w.generated->reusedScatterObjects>0,
              "terrain edit reroutes and restores a road beyond the brush with active scatter");
        compareCold(w);
    }
}
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QStandardPaths::setTestModeEnabled(true);
    try {
        checkSnow(snowyRoad(128));
        checkSnow(snowyRoad(512));
        checkRoadEditing(256);
        checkRoadEditing(512);
        checkFixedGrade();
        checkSavedRoad();
        checkSculptedDetour();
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
