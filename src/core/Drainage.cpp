#include "Drainage.h"
#include <bit>
#include <queue>

namespace wb::terrain {
namespace {
bool accumulate(Drainage &d,const Grid *rain,const Grid *sources,float sourceFlow,
                const std::atomic_bool &stop) {
    const int n=int(d.order.size());
    d.flow.resize(n);
    if(!rain&&!sources)std::fill(d.flow.begin(),d.flow.end(),1.f);
    else for(int k=0;k<n;++k) {
        if((k&16383)==0 && stop.load())return false;
        d.flow[k]=float(unit(readAt(rain,k,1))+unit(readAt(sources,k))*sourceFlow);
    }
    for(int i=n-1;i>=0;--i) {
        if((i&16383)==0 && stop.load())return false;
        const int k=d.order[i],b=d.down[k];
        if(b>=0)d.flow[b]+=d.flow[k];
    }
    return !stop.load();
}
// Compare heights in the heap itself. Looking up both heights in the
// full terrain grid for every heap comparison is expensive on large rasters.
// Keep the original ordering of equal heights, including signed zero.
using Key=uint64_t;
Key spillKey(float y,int k) {
    const uint32_t bits=std::bit_cast<uint32_t>(y==0.f?0.f:y);
    const uint32_t sorted=(bits>>31)?~bits:(bits^0x80000000u);
    return (Key(sorted)<<32)|uint32_t(k);
}
bool flood(const Grid &height,int w,int h,const Grid *preserve,const std::atomic_bool &stop,
           Drainage &d,const std::function<void()> &checkpoint) {
    if(w<1||h<1||w>16384||h>16384||height.size()!=size_t(w)*h||stop.load())return false;
    const int n=w*h;
    if(preserve && preserve->size()!=height.size())return false;
    // The frontier and flow grid have disjoint lifetimes.
    Grid().swap(d.flow);
    d.filled=height;
    d.down.assign(n,-2);d.order.clear();d.order.reserve(n);
    std::vector<Key> heap;heap.reserve(n);
    auto outlet=[&](int k) {
        d.down[k]=-1;
        heap.push_back(spillKey(d.filled[k],k));
    };
    for(int z=0;z<h;++z) {
        if(stop.load())return false;
        const int row=z*w;
        if(!z||z+1==h) {
            for(int x=0;x<w;++x)outlet(row+x);
        } else {
            outlet(row);
            if(w>1)outlet(row+w-1);
            if(preserve)for(int x=1;x+1<w;++x)if((*preserve)[row+x]>.5f)outlet(row+x);
        }
    }
    std::priority_queue<Key,std::vector<Key>,std::greater<Key>> q(std::greater<Key>{},std::move(heap));
    // The unprocessed tail of the topological order doubles as a FIFO.
    // A flooded neighbour at or below this spill elevation cannot be reached
    // at a lower level. Finish that flat before extracting another minimum.
    size_t head=0;
    while(head<d.order.size()||!q.empty()) {
        if((head&4095)==0) {
            if(checkpoint)checkpoint();
            if(stop.load())return false;
        }
        if(head==d.order.size()) {
            d.order.push_back(int(uint32_t(q.top())));
            q.pop();
        }
        const int k=d.order[head++],x=k%w,z=k/w;
        auto visit=[&](int b) {
            if(d.down[b]!=-2)return;
            d.down[b]=k;
            if(d.filled[b]<=d.filled[k]) {
                d.filled[b]=d.filled[k];
                d.order.push_back(b);
            } else q.push(spillKey(d.filled[b],b));
        };
        if(x && z && x+1<w && z+1<h) {
            visit(k-w-1);visit(k-w);visit(k-w+1);
            visit(k-1);             visit(k+1);
            visit(k+w-1);visit(k+w);visit(k+w+1);
        } else for(int j=-1;j<=1;++j)for(int i=-1;i<=1;++i) {
            if(z+j>=0 && z+j<h && x+i>=0 && x+i<w)visit(k+j*w+i);
        }
    }
    // Strict descents always leave the flood queue first. Resolve them in
    // cache-friendly row order. Flat cells retain their discovery parents.
    auto slopes=[&](int first,int end) {
        for(int z=std::max(1,first);z<std::min(end,h-1);++z) {
            if(stop.load(std::memory_order_relaxed))return;
            for(int k=z*w+1;k<(z+1)*w-1;++k) {
                if(d.down[k]<0)continue;
                double best=0;
                for(int j=-1;j<=1;++j)for(int i=-1;i<=1;++i) {
                    const int b=k+j*w+i;
                    const double slope=(d.filled[k]-d.filled[b])*(i&&j?.70710678118:1.);
                    if(slope>best) {d.down[k]=b;best=slope;}
                }
            }
        }
    };
    if(checkpoint)slopes(0,h);
    else bands(w,h,slopes);
    return !stop.load();
}
}
bool route(const Grid &height,int w,int h,const Grid *preserve,const Grid *rain,const Grid *sources,
           float sourceFlow,const std::atomic_bool &stop,Drainage &d,const std::function<void()> &checkpoint) {
    for(auto a:{rain,sources})if(a && a->size()!=height.size())return false;
    return flood(height,w,h,preserve,stop,d,checkpoint) && accumulate(d,rain,sources,sourceFlow,stop);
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
bool drainage(const QString &type,const Op &o,Drainage &d) {
    bool reshape=type=="drainage",wet=type=="moisture";
    if(!reshape&&!wet&&type!="waterways")return false;
    if(!o.src||!o.room(o.out.size()*(d.order.empty()?20:16)))return true;
    int n=o.w*o.h,field=wet?8:int(o.num("field"));
    const double area=std::max(1.,unit(o.num("area"))*n);
    const auto rain=o.get("rain"),sources=o.get("sources");
    for(auto a:{rain,sources})if(a && a->size()!=o.src->size())return true;
    if(d.order.empty() && !flood(*o.src,o.w,o.h,o.get("preserve"),o.stop,d,{})) {
        d.order.clear();
        return true;
    }
    if(reshape) {
        if(field==0)o.out=d.filled;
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
    if(field!=3 && field!=11 && !(field==7 && water) && !accumulate(d,rain,sources,float(area),o.stop))return true;
    if(field==7||field==8) {
        o.map([&](int k,int,int,double,double,double a){
            return (water?(*water)[k]>.5:d.flow[k]>=area||d.filled[k]>a)?0.:1e6;
        });
        bankDistance(o.out,o.w,o.h,o.stop);
    }
    const double logArea=std::log1p(double(n));
    o.map([&](int k,int x,int z,double,double,double a){
        if(field==7)return unit(o.out[k]/radius);
        if(field==11)return double(d.filled[k]>a);
        const int b=d.down[k];
        if(field==3)return b<0?0.:.5+std::atan2(double(b/o.w-z),double(b%o.w-x))/turn;
        const double flow=d.flow[k];
        if(field==2)return unit(std::log1p(flow)/logArea);
        if(field==6)return flow>=area||d.filled[k]>a?double(d.filled[k]):0.;
        const double stream=ease(flow/area-.5);
        if(field==0)return stream;
        const double slope=b<0?0:(d.filled[k]-d.filled[b])*std::max(o.w,o.h);
        const double speed=std::sqrt(unit(slope*.33));
        if(field==4)return speed*stream;
        if(field==8)return unit((1-ease(o.out[k]/radius))*(1-.55*speed)+.35*unit(flow/area));
        const double depth=cut*stream*unit(.4+.25*std::log1p(flow/area))*(1-unit(readAt(hard,k)));
        if(field==5)return std::max(d.filled[k]-a,depth);
        const double wash=depth*(.5+.5*speed),silt=.35*depth*(1-speed);
        if(field==9)return wash;
        if(field==10)return silt;
        return a-wash+silt;
    });
    return true;
}
}
