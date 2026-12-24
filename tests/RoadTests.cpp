#include "core/Mesh.h"
#include "core/World.h"
#include "core/WorldCreation.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace wb;

namespace {
void check(bool ok, const char *message) {
    if (!ok) throw std::runtime_error(message);
}
World flat(int size = 128) {
    WorldOptions o;
    o.width = o.depth = size;
    o.flat = true;
    return World::create(o);
}
void rebuild(World &w, QRect dirty = {}) {
    QString error;
    if (!w.rebuildCreation(error,{},false,false,dirty))
        throw std::runtime_error(error.toStdString());
}
void road(World &w) {
    w.creation.roadNodes={{"a","A",{-40,24,0}},{"b","B",{40,24,0}}};
    w.creation.roadEdges={{"ab","a","b",5,"minecraft:stone"}};
}
int width(const World &w, int x, int y) {
    int n=0;
    for (int z=-8;z<=8;++z)
        if (const auto *p = w.generated->cells.get(w.key(x,y,z)); p && *p == Stone) ++n;
    return n;
}
void sections() {
    auto w=flat();
    road(w);
    auto &e = w.creation.roadEdges[0];
    for (int mode=0;mode<4;++mode) {
        e.followTerrain=mode==0;
        e.bridge=mode==2;
        e.tunnel=mode==3;
        int y=e.bridge?30:e.tunnel?12:24;
        for (auto &n:w.creation.roadNodes) n.position.setY(y);
        for(int size:{1,2,3,4,5,8}) {
            e.width=size;
            rebuild(w);
            check(width(w,0,y)==size, "width mismatch");
            const auto &line=w.generated->roadLines.constFind("ab");
            check(line!=w.generated->roadLines.cend() && line->front().y()==y && line->back().y()==y,"line heights");
        }
        if (!e.bridge && !e.tunnel) continue;
        for (bool distant : {false,true}) {
            const auto mesh=buildChunkMesh(w,0,0,1,distant,false,true);
            for(int x=0;x<16;x++) {
                auto flag=w.generated->geometryCells.get(w.key(x,y,0));
                check(flag && *flag==2,"road geometry classified as a foundation");
                bool visible=false;
                for(size_t i=0;i+2<mesh->opaque.size();i+=3) {
                    const auto &p=mesh->opaque[i],&q=mesh->opaque[i+1],&r=mesh->opaque[i+2];
                    if (p.ny>.99 && p.y==y+1 &&
                        int(std::floor((p.x+q.x+r.x)/3))==x &&
                        int(std::floor((p.z+q.z+r.z)/3))==0) visible=true;
                }
                check(visible,distant ? "bridge or tunnel top missing from distant mesh" :
                                       "bridge or tunnel top missing from near mesh");
            }
        }
    }
}
void grade() {
    auto w=flat();
    road(w);
    auto &e=w.creation.roadEdges[0];
    e.maxSlope=15;
    w.creation.roadNodes[1].position.setY(40);
    for (int z=-5;z<=5;++z)
        for(int x=15;x<=50;++x) w.heights.set(w.column(x,z),57);
    rebuild(w);
    auto heights=w.generated->heights;
    check(w.height(-40,0)==24 && w.height(40,0)==40,"grade pins both ends");
    for (int x=-39;x<=40;++x) check(std::abs(w.height(x,0)-w.height(x-1,0))<=1,"grade jump");
    std::swap(e.from,e.to);
    rebuild(w);
    check(heights==w.generated->heights,"reversing a grade changes it");
    w.creation.roadNodes[1].position.setY(180);
    rebuild(w);
    check(w.generated->heights.empty() && !w.generated->diagnostics.isEmpty(),"infeasible grade must not dig a cliff");
}
void contacts() {
    auto w=flat();
    road(w);
    w.creation.roadNodes.push_back({"north","N",{0,24,-20}});
    w.creation.roadNodes.push_back({"south","S",{0,24,20}});
    w.creation.roadEdges.push_back({"ns","north","south",3,"minecraft:sand"});
    for(auto &e:w.creation.roadEdges)e.followTerrain=true;
    rebuild(w);
    check(w.block(0,24,0)==Stone,"wider route priority");
    std::reverse(w.creation.roadEdges.begin(),w.creation.roadEdges.end());
    rebuild(w);
    check(w.block(0,24,0)==Stone,"junction depends on file order");
    auto &bore=w.creation.roadEdges.back();
    bore.tunnel=true;
    bore.followTerrain=false;
    bore.clearance=6;
    for(int i:{0,1})w.creation.roadNodes[i].position.setY(20);
    rebuild(w);
    for(int y=21;y<=26;++y)
        check(w.block(0,y,0)==Air,"surface road fills tunnel clearance");
    check(w.block(0,20,0)==Stone,"tunnel floor");
}
void split() {
    for(int size : {1,2,4,5}) {
        auto w=flat();
        road(w);
        auto &e=w.creation.roadEdges.front();
        e.followTerrain=true;
        e.width=size;
        e.bend=14;
        e.bendSeed=134;
        e.bendOverride=true;
        rebuild(w);
        const auto original=w.generated->heights;
        QString error;
        auto copy=w.creation;
        check(!splitRoad(copy,w,"ab","mid","mb",1,error) && copy==w.creation,"reject endpoint insertion");
        check(splitRoad(w.creation,w,"ab","mid","mb",.54f,error),"split on actual bend");
        check(w.creation.roadNodes.size()==3 && w.creation.roadEdges.size()==2,"split topology");
        rebuild(w);
        check(w.generated->heights==original,"split rerolled road shape");
        const auto saved=QJsonDocument(saveCreation(w.creation)).toJson(QJsonDocument::Compact);
        check(loadCreation(QJsonDocument::fromJson(saved).object(),copy,error) && copy==w.creation,"guide persistence");
        copy.roadEdges.front().guide[0].setY(900);
        check(!validateCreation(copy,error),"malformed guide");
    }
    auto w=flat();
    road(w);
    w.creation.roadNodes.back().position.setY(40);
    rebuild(w);
    const auto graded=w.generated->heights;
    QString error;
    check(splitRoad(w.creation,w,"ab","mid","mb",.9f,error),"split a graded ramp");
    rebuild(w);
    check(w.generated->heights==graded,"split changed grade at shared cap");
}
void patternedRoad() {
    auto w = flat();
    road(w);
    auto &s = w.creation;
    RoadStyle style{"trail","Trail","minecraft:stone",5};
    style.length = 4;
    for (int row=0; row<style.length; ++row) {
        style.samples.push_back({0,row,"minecraft:stone",45});
        style.samples.push_back({4,row,"",100});
        if (row == 0) style.samples.push_back({2,row,"minecraft:sand",100});
        if (row == 2) style.samples.push_back({2,row,"minecraft:stone",0});
        if (row == 3) style.samples.push_back({2,row,"minecraft:air",100});
    }
    s.roadStyles = {style};
    s.roadEdges.front().styleId = style.id;
    s.roadEdges.front().followTerrain = true;
    rebuild(w);
    int stones = 0;
    for (int x=-40; x<=40; ++x) {
        const int row = (x+40)%4;
        const auto *middle = w.generated->cells.get(w.key(x,24,0));
        if (row < 2) check(middle && *middle == (row ? Stone : Sand),"pattern did not repeat along road");
        else check(!middle,"blank or zero-chance cell was painted over");
        check(!w.generated->cells.contains(w.key(x,24,2)),"blank edge filled");
        if (w.block(x,24,-2) == Stone) ++stones;
    }
    check(stones>12 && stones<65,"probabilistic road edge is uniform");
    const auto original = w.generated;
    QString error;
    check(splitRoad(s,w,"ab","split","tail",.44f,error),"pattern split");
    CreationState copy;
    check(loadCreation(saveCreation(s),copy,error) && copy==s,"road sample round trip");
    rebuild(w,QRect(-10,-3,4,6));
    check(w.generated->cells.size()==original->cells.size(),"pattern split changed road size");
    for (const auto &[key,value]:original->cells) {
        const auto *other = w.generated->cells.get(key);
        check(other && *other==value,"pattern phase or random samples changed after split");
    }
    auto malformed = style.toJson();
    malformed["length"] = 65;
    RoadStyle other;
    check(!RoadStyle::fromJson(malformed,other,error),"oversize road pattern");
    malformed = style.toJson();
    auto samples = malformed["samples"].toArray();
    samples.append(samples.first());
    malformed["samples"] = samples;
    check(!RoadStyle::fromJson(malformed,other,error),"duplicate sample accepted");
    s.roadStyles.front().samples.front().chance = 101;
    check(!validateCreation(s,error),"invalid road probability accepted");
}
void roadControls() {
    auto w = flat();
    road(w);
    auto &s = w.creation;
    auto &e = s.roadEdges.front();
    auto &a = s.roadNodes.front(), &b = s.roadNodes.back();
    a.autoRoute = true;
    a.lift = 10;
    e.followTerrain = true;
    e.maxSlope = 15;
    rebuild(w);
    check(w.height(-40,0)==34 && w.height(40,0)==24 && w.block(-40,34,0)==Stone,"lifted endpoints");
    check(w.block(-40,33,0)!=Air && w.height(-40,3)==33 && w.height(-40,12)==24,
          "missing ground support or abrupt embankment");
    for (int x=-39; x<=40; ++x)
        check(std::abs(w.height(x,0)-w.height(x-1,0))<=1,"lifted ramp has a cliff");
    a.lift = 0;
    a.curve = 100;
    rebuild(w);
    const auto bend = w.generated->roadLines.value("ab");
    check(!bend.empty() && std::any_of(bend.begin(),bend.end(),[](auto p){return std::abs(p.z())>1;}),
          "node bend ignored on automatic road");
    std::swap(a.curve,b.curve);
    rebuild(w);
    check(bend!=w.generated->roadLines.value("ab"),"node bends have no independent influence");
    QString error;
    CreationState copy;
    check(loadCreation(saveCreation(s),copy,error) && copy==s,"node settings round trip");
    auto bad = a.toJson();
    bad["curve"] = 1.5;
    RoadNode invalid;
    check(!RoadNode::fromJson(bad,invalid,error),"fractional curvature accepted");
    b.curve = 0;
    e.maxCut = 2;
    e.width = 3;
    for (int x=-6; x<=6; ++x)
        for (int z=-12; z<=12; ++z)
            w.heights.set(w.column(x,z),70);
    rebuild(w);
    check(w.generated->roadLines.contains(e.id) && !w.generated->heights.contains(w.column(0,0)),
          "automatic node failed to route past cliff");
    a.autoRoute = false;
    rebuild(w);
    check(w.block(0,70,0)==Stone,"disabling auto route did not restore manual path");
    for (int z=w.originZ; z<w.originZ+w.depth; ++z)
        for (int x=w.originX; x<w.originX+w.width; ++x)
            w.heights.set(w.column(x,z),24+std::clamp((x+40)/2,0,40));
    e.maxSlope = 20;
    e.maxCut = 6;
    a.autoRoute = true;
    rebuild(w);
    const auto traverse = w.generated->roadLines.value(e.id);
    check(!traverse.empty() && traverse.front().y()==24 && traverse.back().y()==64,
          "failure to climb a long slope");
    double length = 0;
    for (size_t i=1; i<traverse.size(); ++i) {
        const auto d = traverse[i]-traverse[i-1];
        const double span = std::hypot(d.x(),d.z());
        length += span;
        check(std::abs(d.y()) <= .364*span+.0001,"climb violated maximum grade");
    }
    check(length>110,"insufficient distance for switchback climb");
    const auto graded = w.generated->heights;
    check(splitRoad(s,w,"ab","junction","remainder",.41f,error),"split a climbing road");
    rebuild(w);
    check(w.generated->heights==graded,"inserting a node changed the climbing road");
}
void denseNetwork() {
    auto w=flat(8192);
    auto &state=w.creation;
    for (int row=0;row<64;++row) {
        for (int col=0;col<64;++col) {
            const int index=row*64+col;
            const QString id=QStringLiteral("node-%1").arg(index);
            const QVector3D at(col*16-512,24,row*16-512);
            if (col) {
                RoadEdge edge{QStringLiteral("link-%1").arg(index),state.roadNodes.back().id,id,3,"minecraft:stone"};
                edge.autoRoute=col%16==1;
                edge.followTerrain=!edge.autoRoute;
                state.roadEdges.push_back(std::move(edge));
            }
            state.roadNodes.push_back({id,id,at});
        }
    }
    QElapsedTimer clock;
    clock.start();
    rebuild(w);
    const auto ms=clock.restart();
    check(w.generated->roadLines.size()==4032,"large network dropped links");
    const auto previous=w.generated;
    QString error;
    check(!w.rebuildCreation(error,[](int,const QString &){return false;}) && w.generated==previous,
          "cancelling a dense network committed a partial road");
    state.roadNodes[32].position.setZ(-506);
    rebuild(w,QRect(-18,-514,37,11));
    std::cout<<"8K flat terrain, 4096 nodes, 4032 roads (256 automatic), initial "<<ms
             <<" ms, cancel and move "<<clock.elapsed()<<" ms\n";
    check(w.generated->roadLines.size()==4032 && w.block(0,24,-512)!=Stone &&
          w.block(0,24,-506)==Stone,"dense network retained old endpoint");
}
void routeAndFluid() {
    auto w=flat();
    road(w);
    auto &e=w.creation.roadEdges.front();
    e.autoRoute=true;
    e.width=3;
    e.maxCut=1;
    for (int x=-4;x<=4;++x)
        for (int z=-7;z<=8;++z)
            w.heights.set(w.column(x,z),66);
    rebuild(w);
    auto first=w.generated->heights;
    check(first.contains(w.column(-40,0)) && first.contains(w.column(40,0)),"automatic route missing endpoints");
    check(!first.contains(w.column(0,0)) && !w.generated->roadLines.isEmpty(),"automatic route fails to bypass a ridge");
    for(auto [key,y]:first) check(std::abs(w.heights[key]-y)<=e.maxCut,"automatic cut/fill limit");
    std::swap(e.from,e.to);
    rebuild(w);
    check(w.generated->heights==first,"route depends on connection direction");
    QString error;
    auto bad=w.creation;
    bad.roadEdges.front().maxCut=65;
    check(!validateCreation(bad,error),"cut limit checked");
    w.heights.fill(24);
    w.creation.waterNodes={{"lake","Lake",{0,24,0},9,3}};
    auto &water=w.creation.waterNodes.front();
    water.bank=0;
    for(bool lava:{false,true}) {
        water.lava=lava;
        e.autoRoute=false;
        e.followTerrain=true;
        rebuild(w);
        const auto *channel=w.channel(w.column(0,0));
        check(channel && channel->curtain>channel->bed && w.block(0,channel->bed,0)!=Stone,"wet bed replaced by paint");
        check(!w.generated->diagnostics.isEmpty(),"missing wet crossing diagnostic");
        e.followTerrain=false;
        e.autoRoute=true;
        rebuild(w);
        check(w.generated->roadLines.contains(e.id),"failed to route around fluid");
        for(auto pt:w.generated->roadLines[e.id]) {
            const auto *c=w.channel(w.column(qRound(pt.x()),qRound(pt.z())));
            check(!c || c->curtain<=c->bed,"automatic centreline crosses fluid");
        }
    }
}
void partial() {
    auto w=flat(256);
    road(w);
    auto &s=w.creation;
    PcgGraph g;
    g.id="paint";g.surfaceMaterial=true;g.version=2;
    g.nodes={{"one","constant",{{"value",1}}},{"top","output_surface",{{"block","minecraft:sand"},{"depth",1}}}};
    g.connections={{"one","value","top","value"}};
    s.graphs={g};
    s.volumes={{"vol","Surface","paint",{-128,-50,-128},{128,250,128},0}};
    s.roadEdges[0].autoRoute=true;
    s.roadEdges[0].maxCut=1;
    for(int x=-3;x<=3;++x)
        for(int z=-20;z<=18;++z) w.heights.set(w.column(x,z),72);
    rebuild(w);
    w.creation.roadNodes[0].position.setZ(-10);
    auto complete=w;
    rebuild(complete);
    rebuild(w, QRect(-41,-11,3,12));
    auto &a=*w.generated,&b=*complete.generated;
    check(a.roadLines==b.roadLines && a.heights==b.heights && a.cells.size()==b.cells.size(),"local roads differ");
    for(const auto &[k,value]:a.cells) {
        auto *other=b.cells.get(k);
        check(other && *other==value,"stale road cell");
    }
    for(int z=-128;z<128;++z)
        for(int x=-128;x<128;++x)
            check(w.block(x,w.height(x,z),z)==complete.block(x,complete.height(x,z),z),"stale surface after reroute");
    check(a.evaluatedSurfaceColumns<b.evaluatedSurfaceColumns,"road edit forced a full repaint");

    s.roadEdges.front().autoRoute=false;
    s.roadEdges.front().tunnel=true;
    s.roadNodes.front().position={-40,20,0};
    s.roadNodes.back().position={40,20,0};
    s.graphs.front().nodes.back().parameters["depth"]=8;
    rebuild(w);
    for (bool replay : {false,true}) {
        if (replay) rebuild(w,QRect(90,90,3,3));
        check(w.block(20,20,0)==Stone,"soil buried tunnel floor");
        for(int y=21;y<=25;++y)
            check(w.block(20,y,0)==Air,"soil refilled tunnel clearance");
        check(w.block(20,24,-30)==Sand,"tunnel disabled unrelated paint");
    }
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc,argv);
    try {
        grade();
        contacts();
        split();
        routeAndFluid();
        partial();
        patternedRoad();
        roadControls();
        sections();
        denseNetwork();
        std::cout<<"Road route, width, junction, mesh, persistence and local repaint tests passed\n";
    } catch(const std::exception &e) {
        std::cerr<<e.what()<<"\n";
        return 1;
    }
    return 0;
}
