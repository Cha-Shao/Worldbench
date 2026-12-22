#include "TerrainOps.h"
#include "TerrainColor.h"
#include "Perlin.h"
#include <array>
#include <numeric>
namespace wb::terrain {
namespace {
// Two separable monotone windows. Scratch space per stripe depends on the
// longest scanline, never on area * radius.
void morph(const Op &o) {
    if(!o.src || !o.room(o.out.size()*sizeof(float)+size_t(std::max(o.w,o.h))*10*sizeof(int)))return;
    const double d=std::clamp(o.num("radius"),-512.,512.);
    Grid tmp(o.out.size());
    auto sweep=[&](int n,int lines,int step,int jump,const Grid &src,Grid &dst) {
        int r=int(std::round(std::abs(d)*(n-1)/512));
        bands(n,lines,[&](int first,int end){
            std::vector<int> q(n);
            for(int line=first;line<end && !o.stop.load();++line) {
                int a=0,b=0,j=0,base=line*jump;
                auto v=[&](int i){return src[base+i*step];};
                for(int i=0;i<n;++i) {
                    while(a<b && q[a]<i-r)++a;
                    while(j<n && j<=i+r) {
                        while(a<b && (d>=0?v(q[b-1])<=v(j):v(q[b-1])>=v(j)))--b;
                        q[b++]=j++;
                    }
                    int k=base+i*step;
                    dst[k]=(&dst==&o.out && o.mask)?std::lerp((*o.src)[k],v(q[a]),std::clamp((*o.mask)[k],0.f,1.f)):v(q[a]);
                }
            }
        });
    };
    sweep(o.w,o.h,1,o.w,*o.src,tmp);
    if(!o.stop.load())sweep(o.h,o.w,o.w,1,tmp,o.out);
}
void equalize(const Op &o) {
    if(!o.src)return;
    auto bin=[](double v){return int(unit(v)*65535+.5);};
    std::vector<int> hist(65536);
    for(size_t k=0;k<o.src->size();++k) {
        if((k&16383)==0 && o.stop.load())return;
        ++hist[bin((*o.src)[k])];
    }
    std::partial_sum(hist.begin(),hist.end(),hist.begin());
    const int start=*std::find_if(hist.begin(),hist.end(),[](int v){return v>0;});
    const double f=unit(o.num("strength"));
    o.map([&](int,int,int,double,double,double r) {
        return start<hist.back()?std::lerp(r,double(hist[bin(r)]-start)/(hist.back()-start),f):r;
    });
}
void snow(const Op &o) {
    if(!o.src||!o.room(o.out.size()*(sizeof(float)+sizeof(int))))return;
    const double level=o.num("snowLine"),thick=unit(o.num("thickness")),angle=o.num("direction")*turn/360;
    const double c=std::cos(angle),s=std::sin(angle),wind=unit(o.num("drift"));
    const double limit=unit(o.num("talus"))*512/std::max(o.w,o.h);
    o.map([&](int,int x,int z,double,double,double v) {
        double facing=(o.at(x+1,z)-o.at(x-1,z))*o.w*c+(o.at(x,z+1)-o.at(x,z-1))*o.h*s;
        return thick*ease(.5+(v-level)*10)*std::clamp(1-wind*facing*.3,0.,2.);
    },false);
    Grid moving(o.out.size());
    std::vector<int> down(o.out.size());
    for(int j=0;j<std::clamp(int(o.num("iterations")),0,16);++j) {
        bands(o.w,o.h,[&](int first,int end) {
            for(int z=first;z<end && !o.stop.load();++z)for(int x=0;x<o.w;++x) {
                int k=z*o.w+x,d=k;
                auto surface=[&](int i){return (*o.src)[i]+o.out[i];};
                for(int b:{x?k-1:k,x+1<o.w?k+1:k,z?k-o.w:k,z+1<o.h?k+o.w:k})
                    if(surface(b)<surface(d))d=b;
                down[k]=d;
                moving[k]=float(std::min(double(o.out[k]),.35*std::max(0.,surface(k)-surface(d)-limit)));
            }
        });
        if(o.stop.load())return;
        for(size_t k=0;k<down.size();++k) {
            if((k&65535)==0&&o.stop.load())return;
            o.out[k]-=moving[k];o.out[down[k]]+=moving[k];
        }
    }
    const bool thickness=o.num("field")!=0;
    o.map([&](int k,int,int,double,double,double r) {
        return (thickness?0:r)+o.out[k]*unit(readAt(o.mask,k,1));
    },false);
}
}
bool filters(const QString &type,const Op &o) {
    if(type=="morph"){morph(o);return true;}
    if(type=="equalize"){equalize(o);return true;}
    if(type=="snowpack"){snow(o);return true;}
    const double angle=o.num("direction")*turn/360,c=std::cos(angle),s=std::sin(angle);
    const int mode=int(o.num("boundary"));
    if(type=="displace") {
        const int style=int(o.num("vectorMode"));
        auto gx=o.get("dx"),gz=o.get("dz"),a=o.get("angle"),mag=o.get("amount"),guide=o.get("guide");
        if(!style&&!mode&&!gx&&!gz&&!a&&!mag)return false; // original raster spacing
        const double distance=std::clamp(o.num("distance"),-4096.,4096.)/512;
        const bool signedMap=o.num("bipolar",1)!=0;
        o.map([&](int k,int,int,double u,double v,double r) {
            if(!distance||(o.mask&&(*o.mask)[k]<=0))return r;
            auto offset=[&](const Grid *g,double fallback) {
                if(!g)return fallback;
                const double t=unit((*g)[k]);
                return signedMap?t*2-1:t;
            };
            double dx,dz;
            if(style==2||gx||gz){dx=offset(gx,0);dz=offset(gz,0);}
            else {
                double theta=angle+unit(readAt(a,k))*turn;
                double d=offset(mag?mag:guide,a||style==1?1.:0.);
                dx=d*std::cos(theta);dz=d*std::sin(theta);
            }
            return o.sample(o.src,u+dx*distance,v+dz*distance,mode);
        });
        return true;
    }
    if(type=="transform"||type=="flip") {
        const bool flip=type=="flip";
        const int axis=int(o.num("axis"));
        const double cx=o.num("centerX"),cz=o.num("centerZ"),tx=o.num("translateX"),tz=o.num("translateZ");
        const double zx=std::max(.001,o.num("zoomX")),zz=std::max(.001,o.num("zoomZ"));
        o.map([&](int,int,int,double u,double v,double) {
            if(flip) {
                if(axis==2)std::swap(u,v);
                if(axis==0||axis==3)u=1-u;
                if(axis==1||axis==3)v=1-v;
                return o.sample(o.src,u,v);
            }
            double x=u-cx-tx,z=v-cz-tz;
            return o.sample(o.src,cx+(x*c+z*s)/zx,cz+(z*c-x*s)/zz,mode);
        });
        return true;
    }
    if(type=="point_curve") {
        std::vector<std::pair<double,double>> p;
        for(auto v:o.params.value("points").toArray())p.emplace_back(v.toArray().at(0).toDouble(),v.toArray().at(1).toDouble());
        const bool cubic=o.num("interpolation")!=0;
        o.map([&](int,int,int,double,double,double r){
            if(r<=p.front().first)return p.front().second;
            auto next=std::upper_bound(p.begin(),p.end(),r,[](double v,const auto &q){return v<q.first;});
            if(next==p.end())return p.back().second;
            auto left=next-1;
            double t=(r-left->first)/(next->first-left->first);
            return std::lerp(left->second,next->second,cubic?ease(t):t);
        });
        return true;
    }
    const double fade=unit(o.num("feather"));
    if(type=="switch") {
        std::vector<const Grid*> candidates;
        for(auto k:{"a","b","c","d"})if(auto g=o.get(k))candidates.push_back(g);
        if(candidates.empty())return true;
        const bool color=o.num("rgb")!=0;
        auto weight=o.get("t");double t=o.num("t");
        o.map([&](int k,int,int,double,double,double) {
            double q=unit(readAt(weight,k,t))*candidates.size()-.5;
            int i=std::clamp(int(std::floor(q)),0,int(candidates.size()-1));
            if(i==candidates.size()-1)return readAt(candidates.back(),k);
            const double t=fade?ease((q-i-.5)/fade+.5):double(q-i>=.5);
            const double a=readAt(candidates[i],k),b=readAt(candidates[i+1],k);
            if(!color)return std::lerp(a,b,t);
            auto mix=[&](int l,int r){return qRound(std::lerp(double(l),double(r),t));};
            return packed(mix(qRed(rgb(a)),qRed(rgb(b))),mix(qGreen(rgb(a)),qGreen(rgb(b))),mix(qBlue(rgb(a)),qBlue(rgb(b))));
        });
        return true;
    }

    enum Kind { Noise,AO,Bias,Clamp,Chance,Ramp,Aspect,Curve,Rough,World,Strata,Coast,Blur,Terrace };
    static const QStringList ops{"addnoise","occlusion","biasgain","limit_height","chance","ramp","aspect","curvature",
        "roughness","worldheight","strata","coast","blur","terrace"};
    int kind=int(ops.indexOf(type));
    if(kind<0 || (kind==Blur&&!o.num("blurMode")) ||
       (kind==Terrace&&!o.num("stepHeight")&&!o.num("variation")&&!o.num("plateau")))return false;
    const double f=512/std::clamp(o.num("scale"),.125,4096.),strength=o.num("strength");
    const unsigned seed=unsigned(int(o.num("seed")));
    const double bias=std::clamp(o.num("bias"),.001,.999),gain=std::clamp(o.num("gain"),.001,.999);
    const double lo=o.num("min"),hi=o.num("max"),density=unit(o.num("density"));
    const double period=std::max(.0001,o.num("period")),offset=o.num("offset"),skew=std::clamp(o.num("skew"),.001,.999);
    const double elev=o.num("elevation")*turn/360,az=std::cos(elev),up=std::sin(elev);
    const double tol=std::cos(std::clamp(o.num("tolerance"),0.,180.)*turn/360);
    const double r=std::clamp(o.num("radius"),1.,128.);
    const int rx=std::max(1,int(std::round(r*(o.w-1)/512))),rz=std::max(1,int(std::round(r*(o.h-1)/512)));
    const bool relative=o.num("relative")!=0;
    const double edge=std::max(.0001,o.num("feather"));
    const double tilt=o.num("tilt"),warp=o.num("warp");
    const bool weight=o.num("field")!=0;
    const double sea=(o.sea+o.num("seaOffset")-o.low)/std::max(1,o.high-o.low);
    const double width=std::max(.0001,o.num("width")),deposit=unit(o.num("depositRate"));
    auto guide=o.get("guide"),noise=o.get("noise"),hard=o.get("hardness"),dist=o.get("distance");
    const bool bilateral=o.num("blurMode")==2;
    const double sigma=std::max(.0001,o.num("range"));
    const double step=o.num("stepHeight")>0?std::max(.0001,o.num("stepHeight")):1./std::clamp(o.num("steps"),1.,256.);
    const double variation=o.num("variation"),plateau=std::clamp(o.num("plateau"),-.49,.49),soft=std::max(.001,o.num("softness"));
    o.map([&](int k,int x,int z,double u,double v,double a) {
        auto biasCurve=[](double x,double b){return x/((1/b-2)*(1-x)+1);};
        switch(kind) {
        case Noise: return a+strength*((noise?(*noise)[k]:perlin2D(u*f,v*f,seed))-.5)*2;
        case Bias: {
            double q=biasCurve(unit(a),bias);
            return q<.5?.5*biasCurve(2*q,1-gain):1-.5*biasCurve(2-2*q,1-gain);
        }
        case Clamp:return std::clamp(a,std::min(lo,hi),std::max(lo,hi));
        case Chance:return double(randomAt(int(u*f),int(v*f),seed)<density*unit(o.src?a:1));
        case Ramp: {
            double t=(a-offset)/period;t-=std::floor(t);
            return t<skew?t/skew:(1-t)/(1-skew);
        }
        case World: {
            double y=o.low+a*(o.high-o.low)-(relative?o.sea:0);
            return ease((y-lo)/edge+.5)*ease((hi-y)/edge+.5);
        }
        case Strata: {
            double t=(a+tilt*(u*c+v*s)+warp*(readAt(guide,k,.5)-.5))/period;
            double b=.5+.5*std::cos(t*turn);
            return weight?b:a+strength*(b-.5);
        }
        case Coast:case Aspect: {
            double dx=(o.at(x+1,z)-o.at(x-1,z))*.5*(o.w-1),dz=(o.at(x,z+1)-o.at(x,z-1))*.5*(o.h-1);
            double inv=1/std::sqrt(dx*dx+dz*dz+1);
            if(kind==Aspect)return ease((((-dx*c-dz*s)*az+up)*inv-tol)/std::max(.00001,fade)+.5);
            double d=readAt(dist,k,a-sea);
            double amount=(1-ease(std::abs(d)/width))*unit(strength)*(1-unit(readAt(hard,k)));
            double wave=unit(.5-(dx*c+dz*s)*inv*.5);
            return a+amount*(a>sea?-(a-sea)*(.3+.7*wave):deposit*(sea-a));
        }
        case Blur: {
            double sum=a,count=1;
            for(int i=1;i<=std::min(32,int(r));++i)for(int j:{-i,i}) {
                auto mix=[&](double b) {
                    double mass=bilateral?1/(1+sq((b-a)/sigma)):1;
                    count+=mass;sum+=mass*b;
                };
                if(bilateral){mix(o.at(x+j,z));mix(o.at(x,z+j));}
                else mix(o.at(x+int(std::round(c*j)),z+int(std::round(s*j))));
            }
            return sum/count;
        }
        case Terrace: {
            double q=a/step+variation*(perlin2D(u*24,v*24,seed)-.5);
            double base=std::floor(q);
            return step*(base+ease((q-base-.5-plateau)/soft+.5));
        }
        default: {
            double sum=0;
            for(int j=-1;j<=1;++j)for(int i=-1;i<=1;++i) {
                if(!i&&!j)continue;
                double d=o.at(x+i*rx,z+j*rz)-a;
                if(kind==AO) {
                    double t=std::max({0.,d,o.at(x+i*rx/2,z+j*rz/2)*2-2*a,
                        4*(o.at(x+i*rx/4,z+j*rz/4)-a)})*512/r;
                    sum+=t/std::sqrt(1+t*t);
                } else sum+=kind==Curve?-d:std::abs(d);
            }
            return unit((kind==Curve?.5:kind==AO?1.:0.)+(kind==AO?-1:1)*sum*strength/8);
        }
        }
    });
    return true;
}
}
