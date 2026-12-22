#include "Drainage.h"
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
}
bool route(const Grid &height,int w,int h,const Grid *preserve,const Grid *rain,const Grid *sources,
           float sourceFlow,const std::atomic_bool &stop,Drainage &d,const std::function<void()> &checkpoint) {
    if(w<1||h<1||w>16384||h>16384||height.size()!=size_t(w)*h||stop.load())return false;
    const int n=w*h;
    for(auto a:{preserve,rain,sources})if(a && a->size()!=height.size())return false;
    d.filled=height;
    d.down.assign(n,-2);d.order.clear();d.order.reserve(n);
    auto later=[&](int a,int b) {
        return d.filled[a]==d.filled[b]?a>b:d.filled[a]>d.filled[b];
    };
    std::vector<int> heap;heap.reserve(n);
    std::priority_queue<int,std::vector<int>,decltype(later)> q(later,std::move(heap));
    for(int z=0;z<h;++z) {
        if(stop.load())return false;
        for(int x=0;x<w;++x) {
            const int k=z*w+x;
            if(x==0||z==0||x+1==w||z+1==h||readAt(preserve,k)>.5) {
                d.down[k]=-1;
                q.push(k);
            }
        }
    }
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
            d.order.push_back(q.top());
            q.pop();
        }
        const int k=d.order[head++],x=k%w,z=k/w;
        double best=0;
        for(int j=-1;j<=1;++j)for(int i=-1;i<=1;++i) {
            if(!(i||j)||z+j<0||z+j>=h||x+i<0||x+i>=w)continue;
            int b=k+j*w+i;
            if(d.down[b]==-2) {
                d.down[b]=k;
                if(d.filled[b]<=d.filled[k]) {
                    d.filled[b]=d.filled[k];
                    d.order.push_back(b);
                } else q.push(b);
            }
            // All strict descents have left the heap first. On flats retain
            // the discovery parent so equal elevations cannot form a cycle.
            double slope=(d.filled[k]-d.filled[b])*(i&&j?.70710678118:1.);
            if(d.down[k]>=0 && slope>best) {d.down[k]=b;best=slope;}
        }
    }
    return accumulate(d,rain,sources,sourceFlow,stop);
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
    if(d.order.empty()) {
        if(!route(*o.src,o.w,o.h,o.get("preserve"),rain,sources,float(area),o.stop,d))return true;
    } else if(!reshape && !accumulate(d,rain,sources,float(area),o.stop))return true;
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
