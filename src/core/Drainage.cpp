#include "Drainage.h"
#include "World.h"
#include <QUuid>
#include <QSet>
#include <queue>

namespace wb::terrain {
bool route(const Grid &height,int w,int h,const Grid *preserve,const Grid *rain,const Grid *sources,
           float sourceFlow,const std::atomic_bool &stop,Drainage &d) {
    if(w<1||h<1||w>16384||h>16384||height.size()!=size_t(w)*h||stop.load())return false;
    const int n=w*h;
    for(auto a:{preserve,rain,sources})if(a && a->size()!=height.size())return false;
    d.filled=height;
    d.down.assign(n,-2);d.order.clear();d.order.reserve(n);
    d.flow.resize(n);
    auto later=[&](int a,int b) {
        return d.filled[a]==d.filled[b]?a>b:d.filled[a]>d.filled[b];
    };
    std::vector<int> heap;heap.reserve(n);
    std::priority_queue<int,std::vector<int>,decltype(later)> q(later,std::move(heap));
    for(int z=0;z<h;++z) {
        if(stop.load())return false;
        for(int x=0;x<w;++x) {
            const int k=z*w+x;
            d.flow[k]=float(unit(readAt(rain,k,1))+unit(readAt(sources,k))*sourceFlow);
            if(x==0||z==0||x+1==w||z+1==h||readAt(preserve,k)>.5) {
                d.down[k]=-1;
                q.push(k);
            }
        }
    }
    while(!q.empty()) {
        if((d.order.size()&4095)==0 && stop.load())return false;
        const int k=q.top(),x=k%w,z=k/w;
        q.pop();d.order.push_back(k);
        double best=0;
        for(int j=-1;j<=1;++j)for(int i=-1;i<=1;++i) {
            if(!(i||j)||z+j<0||z+j>=h||x+i<0||x+i>=w)continue;
            int b=k+j*w+i;
            if(d.down[b]==-2) {
                d.down[b]=k;
                d.filled[b]=std::max(d.filled[b],d.filled[k]);
                q.push(b);
            }
            // All strict descents have left the heap first. On flats retain
            // the discovery parent so equal elevations cannot form a cycle.
            double slope=(d.filled[k]-d.filled[b])*(i&&j?.70710678118:1.);
            if(d.down[k]>=0 && slope>best) {d.down[k]=b;best=slope;}
        }
    }
    for(int i=n-1;i>=0;--i) {
        if((i&16383)==0 && stop.load())return false;
        const int k=d.order[i],b=d.down[k];
        if(b>=0)d.flow[b]+=d.flow[k];
    }
    return !stop.load();
}
namespace {
void bankDistance(Grid &dist,int w,int h,const std::atomic_bool &stop) {
    for(int s:{1,-1}) {
        for(int z=s>0?0:h-1;z>=0&&z<h;z+=s) {
            if(stop.load())return;
            for(int x=s>0?0:w-1;x>=0&&x<w;x+=s) {
                int k=z*w+x;
                if(x-s>=0&&x-s<w)dist[k]=std::min(dist[k],dist[k-s]+1);
                if(z-s>=0&&z-s<h) {
                    int b=k-s*w;
                    dist[k]=std::min(dist[k],dist[b]+1);
                    if(x)dist[k]=std::min(dist[k],dist[b-1]+1.414214f);
                    if(x+1<w)dist[k]=std::min(dist[k],dist[b+1]+1.414214f);
                }
            }
        }
    }
}
}
bool drainage(const QString &type,const Op &o) {
    bool reshape=type=="drainage",wet=type=="moisture";
    if(!reshape&&!wet&&type!="waterways")return false;
    if(!o.src||!o.room(o.out.size()*20))return true;
    int n=o.w*o.h,field=wet?8:int(o.num("field"));
    const double area=std::max(1.,unit(o.num("area"))*n);
    Drainage d;
    if(!route(*o.src,o.w,o.h,o.get("preserve"),o.get("rain"),o.get("sources"),float(area),o.stop,d))return true;
    if(reshape) {
        if(field==0)o.out.swap(d.filled);
        else if(field==1)o.map([&](int k,int,int,double,double,double a){return d.filled[k]-a;});
        else if(field==2) {
            for(int k:d.order) {
                if((k&16383)==0 && o.stop.load())return true;
                int b=d.down[k];
                if(b>=0&&d.filled[k]>(*o.src)[k]&&d.filled[b]==(*o.src)[b])o.out[b]=1;
            }
        } else for(int k:d.order) {
            if((k&16383)==0 && o.stop.load())return true;
            o.out[k]=d.down[k]<0?float(randomAt(k%o.w,k/o.w,137)):o.out[d.down[k]];
        }
        return true;
    }
    const double cut=unit(o.num("cut")),radius=std::max(1.,o.num("radius")*std::max(o.w,o.h)/512.);
    auto hard=o.get("hardness"),water=o.get("water");
    if(field==7||field==8) {
        o.map([&](int k,int,int,double,double,double a){
            return (water?(*water)[k]>.5:d.flow[k]>=area||d.filled[k]>a)?0.:1e6;
        });
        bankDistance(o.out,o.w,o.h,o.stop);
    }
    o.map([&](int k,int x,int z,double,double,double a){
        const int b=d.down[k];
        const double flow=d.flow[k],slope=b<0?0:(d.filled[k]-d.filled[b])*std::max(o.w,o.h);
        const double stream=ease(flow/area-.5),speed=std::sqrt(unit(slope*.33));
        const double depth=cut*stream*unit(.4+.25*std::log1p(flow/area))*(1-unit(readAt(hard,k)));
        const double wash=depth*(.5+.5*speed),silt=.35*depth*(1-speed);
        switch(field) {
        case 1:return a-wash+silt;
        case 2:return unit(std::log1p(flow)/std::log1p(double(n)));
        case 3:return b<0?0.:.5+std::atan2(double(b/o.w-z),double(b%o.w-x))/turn;
        case 4:return speed*stream;
        case 5:return std::max(d.filled[k]-a,depth);
        case 6:return flow>=area||d.filled[k]>a?double(d.filled[k]):0.;
        case 7:return unit(o.out[k]/radius);
        case 8:return unit((1-ease(o.out[k]/radius))*(1-.55*speed)+.35*unit(flow/area));
        case 9:return wash;
        case 10:return silt;
        case 11:return double(d.filled[k]>a);
        default:return stream;
        }
    });
    return true;
}
}

namespace wb {

// Extract a compact, editable graph from a bounded analysis grid. Work on a
// copy so cancellation, an empty catchment or a failed validation cannot
// remove the previously generated reaches.
bool createWaterNetwork(const World &w,CreationState &target,double threshold,int streams,
                        const std::atomic_bool &stop,QString &error,const QString &sourceId,
                        bool makeLakes,bool useWetness) {
    using namespace terrain;
    const auto fail=[&](const QString &s){error=s;return false;};
    if(!std::isfinite(threshold)||threshold<.0001||threshold>1||streams<1||streams>128||
       w.width<4||w.depth<4)return fail("请检查汇水面积和支流数量");
    if(stop.load())return false;
    auto state=target;
    QSet<QString> keep,molten;
    for(const auto &n:state.waterNodes) {
        if(!n.automatic || n.locked || n.id==sourceId || n.lava)keep.insert(n.id);
        if(n.lava)molten.insert(n.id);
    }
    auto retained=[&](const WaterEdge &e){return !e.automatic||e.locked||molten.contains(e.from)||molten.contains(e.to);};
    for(const auto &e:state.waterEdges)if(retained(e)) {keep.insert(e.from);keep.insert(e.to);}
    QSet<QString> removed;
    std::erase_if(state.waterEdges,[&](auto &e) {
        if(retained(e))return false;
        removed.insert(e.id);return true;
    });
    std::erase_if(state.waterNodes,[&](auto &n) {
        if(keep.contains(n.id))return false;
        removed.insert(n.id);return true;
    });
    for(auto i=state.bedEdits.begin();i!=state.bedEdits.end();)
        if(removed.contains(i->owner))i=state.bedEdits.erase(i);else ++i;
    const int step=std::max(1,(std::max(w.width,w.depth)+511)/512);
    const int nx=(w.width-1)/step+1,nz=(w.depth-1)/step+1,n=nx*nz;
    const auto xOf=[&](int k){return w.originX+k%nx*step;};
    const auto zOf=[&](int k){return w.originZ+k/nx*step;};
    const auto indexOf=[&](int x,int z) {
        return std::clamp((z-w.originZ+step/2)/step,0,nz-1)*nx+std::clamp((x-w.originX+step/2)/step,0,nx-1);
    };
    Grid heights(n),outlets(n),rain(useWetness?n:0);
    std::vector<int> owner(n,-1);
    int source=-1;
    for(int j=0;j<int(state.waterNodes.size());++j) {
        const auto &node=state.waterNodes[j];
        if(!node.enabled)continue;
        const int x=qRound(node.position.x()),z=qRound(node.position.z());
        int k=indexOf(x,z);
        if(node.basin||node.excludeSea)outlets[k]=1;
        if(!node.lava && !node.excludeSea && source!=k)owner[k]=j;
        if(node.id==sourceId && !node.lava && !node.basin && !node.excludeSea) {
            source=k;owner[k]=j;
        }
    }
    if(!sourceId.isEmpty()&&source<0)return fail("请选择一个启用的水系河道节点作为源头");
    for(int k=0;k<n;++k) {
        if((k&511)==0&&stop.load())return false;
        const int x=xOf(k),z=zOf(k);
        heights[k]=float(w.heights[w.column(x,z)]);
        if(heights[k]<=w.seaLevel&&!w.seaExcluded(x,z))outlets[k]=1;
        if(useWetness)rain[k]=float(terrainChannelsAt(w.heights.instances,x,z,{})[0]);
    }
    const auto [lowest,highest]=std::minmax_element(heights.begin(),heights.end());
    if(source<0 && *lowest==*highest)return fail("地形完全平坦，请指定河源或先塑造地势");
    Drainage d;
    if(!route(heights,nx,nz,&outlets,useWetness?&rain:nullptr,nullptr,0,stop,d))return false;
    const float area=float(std::max(2.,threshold*n));
    std::vector<unsigned char> upstream(n),claimed(n);
    for(int k:d.order)if(d.down[k]>=0 && d.flow[k]>=area)++upstream[d.down[k]];
    std::vector<std::pair<int,int>> candidates;
    std::vector<int> len(n);
    for(int k:d.order) {
        if(d.down[k]>=0)len[k]=1+len[d.down[k]];
        if(d.flow[k]>=area && !upstream[k] && len[k]>=3 && !outlets[k])candidates.emplace_back(-len[k],k);
    }
    std::sort(candidates.begin(),candidates.end());
    if(source>=0)candidates={{0,source}};
    const int spacing=std::max(3,64/step);
    const size_t oldCount=state.waterEdges.size();
    int accepted=0,lakes=0;
    const QString prefix=QUuid::createUuid().toString(QUuid::Id128);
    auto append=[&](int k,bool basin,int width,int depth,int level) {
        WaterNode node;
        node.id=prefix+"-n"+QString::number(state.waterNodes.size());
        node.name=QString(basin?"汇水湖 · %1":"汇流点 · %1").arg(state.waterNodes.size()+1);
        node.position={float(xOf(k)),float(std::clamp(level,-62,318)),float(zOf(k))};
        node.width=basin?9:width;node.depth=basin?3:depth;
        node.basin=basin;node.automatic=true;
        state.waterNodes.push_back(node);
        return int(state.waterNodes.size())-1;
    };
    for(auto [score,start]:candidates) {
        if(stop.load())return false;
        if(accepted>=streams || state.waterNodes.size()>=4095 || state.waterEdges.size()>=4095)break;
        if(claimed[start])continue;
        std::vector<int> chain{start};
        for(int k=d.down[start];k>=0;k=d.down[k]) {
            chain.push_back(k);
            if(claimed[k]||owner[k]>=0||outlets[k])break;
        }
        if(chain.size()<2 || (chain.size()-1)*step<3)continue;
        if(source<0 && heights[start]<=heights[chain.back()] && d.filled[start]<=d.filled[chain.back()])continue;
        std::vector<int> marks{0};
        for(int j=1;j+1<int(chain.size());++j) {
            int k=chain[j];
            if(j-marks.back()>=spacing || upstream[k]>=2) {
                if((j-marks.back())*step>=3 && (chain.size()-1-j)*step>=3)marks.push_back(j);
            }
        }
        marks.push_back(int(chain.size())-1);
        if(state.waterNodes.size()+marks.size()>4096 || state.waterEdges.size()+marks.size()>4096 ||
           state.waterNodes.size()+marks.size()>target.waterNodes.size()+512)break;
        int previous=-1;
        const auto oldNodes=state.waterNodes.size(),oldEdges=state.waterEdges.size();
        std::vector<std::pair<int,int>> attached;
        for(int j:marks) {
            int k=chain[j],id=owner[k];
            const double flow=std::max(1.,double(d.flow[k]/area));
            if(id<0) {
                const double slope=d.down[k]<0?0:std::max(0.,double(d.filled[k]-d.filled[d.down[k]])/step);
                const int width=std::clamp(qRound(3+std::sqrt(flow)*1.7/(1+slope*.2)),3,31);
                const int depth=std::clamp(qRound(1+std::log1p(flow)+slope*.5),1,9);
                const bool lake=makeLakes && lakes<8 && d.filled[k]-heights[k]>=2 && !outlets[k];
                id=append(k,lake,width,depth,int(lake?d.filled[k]:heights[k]));
                if(lake)++lakes;
            }
            if(previous>=0) {
                const auto &a=state.waterNodes[previous],&b=state.waterNodes[id];
                const bool duplicate=std::any_of(state.waterEdges.begin(),state.waterEdges.begin()+oldCount,
                    [&](const auto &e){return (a.id==e.from&&b.id==e.to)||(a.id==e.to&&b.id==e.from);});
                if(duplicate || std::hypot(a.position.x()-b.position.x(),a.position.z()-b.position.z())<2) {
                    if(id>=int(oldNodes) && size_t(id)+1==state.waterNodes.size()) {
                        if(b.basin)--lakes;
                        state.waterNodes.pop_back();
                    }
                    continue;
                }
                WaterEdge edge{prefix+"-e"+QString::number(state.waterEdges.size()),a.id,b.id,"natural",64};
                edge.automatic=true;
                state.waterEdges.push_back(edge);
            }
            previous=id;
            attached.emplace_back(j,id);
        }
        if(state.waterEdges.size()==oldEdges) {state.waterNodes.resize(oldNodes);continue;}
        ++accepted;
        size_t at=0;
        for(int j=0;j<int(chain.size());++j) {
            while(at+1<attached.size()&&attached[at].first<j)++at;
            if(!claimed[chain[j]])owner[chain[j]]=attached[at].second;
            claimed[chain[j]]=1;
        }
    }
    if(!accepted || state.waterEdges.size()==oldCount)
        return fail("没有可生成的河段，请降低汇水阈值、调整源头或检查降雨蒙版");
    if(stop.load()||!validateWater(state,error))return false;
    target=std::move(state);
    return true;
}
}
