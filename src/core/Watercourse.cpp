#include "World.h"
#include "Perlin.h"
#include <QHash>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_set>

namespace wb {
int waterLevel(const World &w,const WaterNode &n) {
    const int x=qRound(n.position.x()),z=qRound(n.position.z());
    const int y=n.followGround && w.contains(x,0,z) ? int(w.heights[w.column(x,z)]) : qRound(n.position.y());
    return std::clamp(y,World::MinY+2,World::MaxY-2);
}

bool validateWater(const CreationState &state,QString &error) {
    const auto fail=[&](const QString &msg){error=msg;return false;};
    if (state.waterNodes.size()>4096 || state.waterEdges.size()>4096)
        return fail("水源或水道超过 4096 个，请分区编辑");
    if (state.bedEdits.size()>1000000) return fail("河床编辑超过 100 万列");
    QHash<QString,QVector3D> points;
    for(const auto &n:state.waterNodes) {
        BlockState block;
        if (n.name.trimmed().isEmpty() || !std::isfinite(n.position.lengthSquared()) ||
            std::abs(n.position.x())>10000000 || std::abs(n.position.z())>10000000 ||
            n.position.y()<World::MinY+2 || n.position.y()>World::MaxY-2 ||
            n.width<2 || n.width>256 || n.depth<1 || n.depth>64 || n.bank<0 || n.bank>24 ||
            !parseCreationBlock(n.bed,block,error) || block.name=="minecraft:water" ||
            block.name=="minecraft:lava" || block.name=="minecraft:air" || block.name=="minecraft:cave_air" || block.name=="minecraft:void_air")
            return fail("请检查水源位置、宽度、水深和河床方块");
        points.insert(n.id,n.position);
    }
    QSet<QPair<QString,QString>> links;
    for(const auto &e:state.waterEdges) {
        if(!points.contains(e.from) || !points.contains(e.to) ||
           (e.mode!="auto" && e.mode!="river" && e.mode!="falls") ||
           e.meander<0 || e.meander>100 || e.fallAt<5 || e.fallAt>95)
            return fail("请检查水道两端、类型和落差位置");
        const auto d=points.value(e.from)-points.value(e.to);
        const auto len=std::hypot(d.x(),d.z());
        if(len<2 || len>32768)return fail("两个水源的水平间距须为 2–32768 格");
        const QPair<QString,QString> key{std::min(e.from,e.to),std::max(e.from,e.to)};
        if(links.contains(key))return fail("这两个水源已经相连");
        links.insert(key);
    }
    return true;
}
QRect waterFootprint(const CreationState &s, const QRect &area, const CreationState *other) {
    QRect result;
    if (s.waterNodes.empty()) return result;
    QHash<QString, const WaterNode *> previous, nodes;
    QHash<QString, const WaterEdge *> oldEdges;
    if (other) {
        for (const auto &n : other->waterNodes) previous.insert(n.id, &n);
        for (const auto &e : other->waterEdges) oldEdges.insert(e.id, &e);
    }
    QSet<QString> changed;
    auto include = [&](QRect bounds) {
        if (area.isEmpty() || area.intersects(bounds)) result |= bounds;
    };
    auto center = [](const WaterNode &n) { return QPoint(qRound(n.position.x()), qRound(n.position.z())); };
    for (const auto &n : s.waterNodes) {
        if (!n.enabled) continue;
        nodes.insert(n.id, &n);
        const auto *old = previous.value(n.id);
        if (old && *old == n) continue;
        changed.insert(n.id);
        const int r = int(std::ceil(n.width * .57)) + std::max(n.bank, 1) + 2;
        include(QRect(center(n), QSize(1, 1)).adjusted(-r, -r, r, r));
    }
    for (const auto &e : s.waterEdges) {
        const auto *a = nodes.value(e.from), *b = nodes.value(e.to);
        if (!e.enabled || !a || !b) continue;
        const auto *old = oldEdges.value(e.id);
        if (old && *old == e && !changed.contains(e.from) && !changed.contains(e.to)) continue;
        const int r = std::max(a->width, b->width) / 2 + std::max({a->bank, b->bank, 1})
                      + qRound(32. * e.meander / 100.) + 3;
        include(QRect(center(*a), center(*b)).normalized().adjusted(-r, -r, r, r));
    }
    return result;
}

namespace {
struct Sample {
    double x,z,t,radius;
    int ground,level,depth,bank;
};
struct ChannelHit {
    double distance=2;
    int bed=0,level=0,bank=0;
    QString material, owner;
};
// Route along a corridor perpendicular to the chord. A bounded dynamic program
// scores elevation, excavation and changes of direction; a final smoothing
// pass removes grid zigzags without shifting either endpoint.
std::vector<Sample> path(const World &w,const WaterNode &a,const WaterNode &b,
                         const WaterEdge &edge,const std::function<void()> &checkpoint) {
    const double dx=b.position.x()-a.position.x(),dz=b.position.z()-a.position.z();
    const double length=std::hypot(dx,dz),nx=-dz/length,nz=dx/length;
    const int y0=waterLevel(w,a),y1=waterLevel(w,b);
    const int steps=std::max(2,int(std::ceil(length/3.)));
    const int reach=std::min(32,int(std::round(std::min(32.,length*.23)*edge.meander/100)));
    const int n=reach*2+1;
    const auto ground=[&](double x,double z){
        const int i=qRound(x),j=qRound(z);
        return w.contains(i,0,j)?int(w.heights[w.column(i,j)]):World::MaxY+1000;
    };
    std::vector<double> offset(steps+1);
    if(reach) {
        std::vector<double> prev(n,1e30),cost(n);
        std::vector<unsigned char> parent((steps+1)*n);
        prev[reach]=0;
        for(int i=1;i<=steps;++i) {
            if(!(i%128))checkpoint();
            const double t=double(i)/steps;
            const double x=a.position.x()+t*dx,z=a.position.z()+t*dz;
            const double wish=reach*(perlin2D(x/34,z/34,739)*2-1)*1.25;
            for(int j=0;j<n;++j) {
                const int shift=j-reach;
                const double h=ground(x+shift*nx,z+shift*nz);
                const double rel=h-std::lerp(y0,y1,t);
                const double valley=std::max(-3.,rel)*.8+std::abs(rel)*.45;
                const double pathBias=(shift-wish)/std::max(1,reach);
                double best=1e30;
                for(int p=std::max(0,j-3);p<=std::min(n-1,j+3);++p) {
                    const auto v=prev[p]+.42*(j-p)*(j-p);
                    if(v<best) {best=v;parent[i*n+j]=static_cast<unsigned char>(p);}
                }
                cost[j]=best+valley+pathBias*pathBias*3.;
            }
            cost.swap(prev);
        }
        int j=reach;
        for(int i=steps;i>0;--i) {offset[i]=j-reach;j=parent[i*n+j];}
        for(int pass=0;pass<3;++pass) {
            auto smooth=offset;
            for(int i=1;i<steps;++i)smooth[i]=(offset[i-1]+2*offset[i]+offset[i+1])*.25;
            offset.swap(smooth);
        }
    }
    std::vector<Sample> result;
    const int count=int(std::ceil(length*1.5));
    result.reserve(count+1);
    int steepest=0,lip=count/2;
    for(int i=0;i<=count;++i) {
        const double t=double(i)/count;
        const int k=std::min(steps-1,int(t*steps));
        const double d=std::lerp(offset[k],offset[k+1],t*steps-k);
        const double x=a.position.x()+dx*t+nx*d,z=a.position.z()+dz*t+nz*d;
        // An even number of blocks is centred between columns. Interpolate
        // that half-cell offset too so a two-wide reach never becomes one.
        const double shift=std::lerp(a.width%2?0.:.5,b.width%2?0.:.5,t);
        result.push_back({x+shift,z+shift,t,std::lerp(double(a.width),double(b.width),t)*.5,ground(x,z),
            qRound(std::lerp(double(y0),double(y1),t)),qRound(std::lerp(double(a.depth),double(b.depth),t)),
            qRound(std::lerp(double(a.bank),double(b.bank),t))});
        if(i>=4 && t>.1 && t<.9) {
            const auto drop=result[i-4].ground-result[i].ground;
            if(drop>steepest) {steepest=drop;lip=i-2;}
        }
    }
    const bool falls=edge.mode=="falls" || (edge.mode=="auto" && y0-y1>=4 && steepest>=4);
    if(edge.mode=="falls")lip=std::clamp(qRound(count*edge.fallAt/100.),1,count);
    int previous=y0;
    for(int i=0;i<=count;++i) {
        auto &p=result[i];
        if(falls) p.level=i<lip?y0:y1;
        else if(i>0 && i<count) {
            const int local=std::clamp(p.ground,p.level-2,p.level+2);
            p.level=std::clamp(qRound(std::lerp(double(p.level),double(local),.55)),y1,previous);
        }
        previous=p.level;
    }
    return result;
}
} // namespace

WaterColumns carveWater(const World &w,const std::function<void()> &checkpoint,WaterfallGuides *guides) {
    const auto &s=w.creation;
    std::unordered_map<int,ChannelHit> hits;
    QHash<QString,const WaterNode *> nodes;
    size_t visits=0;
    auto stamp=[&](const Sample &p,const QString &bed,const QString &owner,bool lake) {
        const double extent=lake?p.radius*1.14+1:p.radius+1;
        for(int z=std::max(w.originZ,int(std::ceil(p.z-extent)));z<=std::min(w.originZ+w.depth-1,int(std::floor(p.z+extent)));++z)
            for(int x=std::max(w.originX,int(std::ceil(p.x-extent)));x<=std::min(w.originX+w.width-1,int(std::floor(p.x+extent)));++x) {
                if(!(++visits%32768))checkpoint();
                if(visits>80000000)throw std::runtime_error("水道采样量过大，请缩小河宽或分段");
                const double dx=x-p.x,dz=z-p.z;
                double d=std::sqrt(dx*dx+dz*dz)/p.radius;
                if(lake && p.radius>=8)d*=1.+.23*(perlin2D(x/11.,z/11.,321)-.5);
                if(d>=1.)continue;
                const int col=w.column(x,z);
                auto &current=hits[col];
                if(d>=current.distance)continue;
                const auto depth=std::max(1,qRound(p.depth*(1.-d*d*d)));
                current={d,std::max(World::MinY+1,p.level-depth),p.level,p.bank,bed,owner};
                if(hits.size()>500000)throw std::runtime_error("河湖覆盖超过 50 万列，请缩小范围");
            }
    };
    for(const auto &node:s.waterNodes)if(node.enabled) {
        const auto &p=node.position;
        if(!w.contains(qRound(p.x()),0,qRound(p.z())))throw std::runtime_error("水源中心须在工程范围内");
        nodes.insert(node.id,&node);
        const int y=waterLevel(w,node);
        const double shift=node.width%2?0.:.5;
        stamp({p.x()+shift,p.z()+shift,0,node.width*.5,y,y,node.depth,node.bank},node.bed,node.id,true);
    }
    for(const auto &edge:s.waterEdges)if(edge.enabled) {
        auto a=nodes.value(edge.from),b=nodes.value(edge.to);
        if(!a || !b)continue;
        const int fromLevel=waterLevel(w,*a),toLevel=waterLevel(w,*b);
        if(fromLevel<toLevel || (fromLevel==toLevel && a->id>b->id))std::swap(a,b);
        const auto line=path(w,*a,*b,edge,checkpoint);
        if (guides && edge.mode!="river" && line.front().level>line.back().level) {
            int percent=edge.mode=="falls"?edge.fallAt:0;
            for(size_t i=1;!percent && i<line.size();++i)
                if(line[i-1].level-line[i].level>=4)percent=std::clamp(qRound(line[i].t*100),5,95);
            if(percent) {
                auto &guide=(*guides)[edge.id];
                guide.percent=percent;
                guide.lip.reserve(91);
                for(int i=5;i<=95;++i) {
                    const auto &sample=line[qRound((line.size()-1)*i/100.)];
                    guide.lip.emplace_back(float(sample.x+.5),float(line.front().level+1),float(sample.z+.5));
                }
            }
        }
        for(size_t i=0;i<line.size();++i) {
            const auto &p=line[i];
            // Avoid re-stamping enormous disks for sub-block advances.
            // Keep every change of level and both ends of a cliff.
            stamp(p,p.t<.5?a->bed:b->bed,edge.id,false);
            const auto stride=std::min(10,int(p.radius*.15));
            for(int j=1;j<stride && i+2<line.size() && line[i+1].level==p.level;++j)++i;
        }
    }
    WaterColumns out;
    // Build the bank outwards in distance rings. The first dry column
    // contains raised water. Further rings ease back into the original
    // ground, including where the river had to cut into a hillside.
    struct Shore { int level, width; QString owner; };
    using Ring=std::unordered_map<int,Shore>;
    Ring ring;
    auto neighbours=[&](int col,auto fn) {
        const int x=w.originX+col%w.width,z=w.originZ+col/w.width;
        for(const auto &delta:std::array<QPoint,4>{{{1,0},{-1,0},{0,1},{0,-1}}}) {
            const int i=x+delta.x(),j=z+delta.y();
            if(w.contains(i,0,j))fn(w.column(i,j));
        }
    };
    // Only enter edited columns connected to a live reach. A waterfall's
    // vertical curtain must never act as the level for lateral expansion.
    const auto editAt=[&](int col,const QString &owner)->const BedEdit * {
        if(s.bedEdits.isEmpty())return nullptr;
        auto it=s.bedEdits.constFind({w.originX+col%w.width,w.originZ+col/w.width});
        return it!=s.bedEdits.cend() && it->owner==owner ? &it.value() : nullptr;
    };
    if(!s.bedEdits.isEmpty()) {
        std::vector<int> frontier;
        for(auto &[col,h]:hits) {
            if(const auto *edit=editAt(col,h.owner)) {
                h.bed=edit->height;
                if(!edit->material.isEmpty())h.material=edit->material;
            }
            if(h.bed<h.level)frontier.push_back(col);
        }
        // Stable ordering resolves competing levels along sloping water.
        std::sort(frontier.begin(),frontier.end());
        for(size_t i=0;i<frontier.size();++i) {
            if(!(i%4096))checkpoint();
            const auto &src=hits.at(frontier[i]);
            neighbours(frontier[i],[&](int c){
                if(hits.contains(c))return;
                const auto *edit=editAt(c,src.owner);
                if(!edit || edit->height>=src.level)return;
                auto next=src;
                next.bed=edit->height;
                next.material=edit->material;
                hits.emplace(c,std::move(next));
                if(hits.size()>500000)throw std::runtime_error("河湖覆盖超过 50 万列，请缩小范围");
                frontier.push_back(c);
            });
        }
    }
    auto offer=[](Ring &r,int index,Shore candidate){
        auto [it,created]=r.emplace(index,candidate);
        const auto &old=it->second;
        if(!created && (candidate.level>old.level || (candidate.level==old.level && (candidate.width>old.width || (candidate.width==old.width && candidate.owner<old.owner)))))
            it->second=candidate;
    };
    size_t inspected=0;
    for(const auto &[col,h]:hits) {
        if(!(++inspected%4096))checkpoint();
        if(h.bed>=h.level) {
            out[col]={h.bed,h.level,h.level,h.material,h.owner};
            continue;
        }
        int curtain=h.level;
        neighbours(col,[&](int c){
            auto it=hits.find(c);
            if(it==hits.end()) offer(ring,c,{h.level,h.bank,h.owner});
            else if(it->second.bed<it->second.level && it->second.level>h.level+1)curtain=std::max(curtain,it->second.level);
        });
        out[col]={h.bed,h.level,curtain,h.material,h.owner};
    }
    std::unordered_set<int> seen;
    for(int distance=1;!ring.empty();++distance) {
        Ring next;
        for(const auto &[col,shore]:ring) {
            if(!(++inspected%4096))checkpoint();
            if(inspected>1000000)throw std::runtime_error("河岸覆盖超过 100 万列，请调小岸坡宽度");
            seen.insert(col);
            const int ground=w.heights[col];
            const double u=double(distance-1)/std::max(1,shore.width);
            const double smooth=u*u*(3.-2.*u);
            int h=shore.width?qRound(std::lerp(double(shore.level),double(ground),smooth)):std::max(shore.level,ground);
            if(ground>shore.level && shore.width) h=std::min(ground,h+1);
            const auto *edit=editAt(col,shore.owner);
            if(edit)h=edit->height;
            // Index unchanged shores for the next stroke too. Dry columns
            // carry the neighbouring level but no water curtain.
            out[col]={h,shore.level,h,edit?edit->material:QString{},shore.owner};
            if(distance<shore.width)
                neighbours(col,[&](int c){
                    if(!hits.contains(c) && !ring.contains(c) && !seen.contains(c))offer(next,c,shore);
                });
        }
        ring.swap(next);
    }
    return out;
}
} // namespace wb
