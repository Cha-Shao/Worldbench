#include "TerrainOps.h"
#include "Perlin.h"
#include "GpuPerlin.h"
#include <QPointF>
#include <array>

namespace wb::terrain {
namespace {
struct Segment {
    double x,z,dx,dz,inv;
};
struct Shape {
    int kind,mode;
    double rise,opacity,inside,outside,rough,width,cx,cz,rx,rz,c,s;
    std::vector<Segment> edges;
    Shape(QJsonObject a) {
        auto n=[&](const char *k,double d=0.){return a.value(k).toDouble(d);};
        kind=a.value("kind").toInt(0);mode=int(n("operation"));
        rise=n("height",1);opacity=unit(n("opacity",1));
        inside=unit(n("inside",.02));outside=unit(n("outside",.02));
        rough=unit(n("rough"));width=unit(n("width",.04));
        double angle=n("angle")*turn/360;
        c=std::cos(angle);s=std::sin(angle);
        std::vector<QPointF> pts;
        for(auto v:a["points"].toArray()) {
            const auto p=v.toArray();pts.emplace_back(p.at(0).toDouble(),p.at(1).toDouble());
        }
        const int count=int(pts.size());
        if(kind>=3) {
            cx=(pts[0].x()+pts[1].x())*.5;cz=(pts[0].y()+pts[1].y())*.5;
            rx=std::abs(pts[0].x()-cx);rz=std::abs(pts[0].y()-cz);return;
        }
        auto last=pts[0];
        auto push=[&](QPointF b) {
            const auto v=b-last;
            const double d=QPointF::dotProduct(v,v);
            if(d>1e-16) edges.push_back({last.x(),last.y(),v.x(),v.y(),1/d});
            last=b;
        };
        for(int i=0;i<(kind==2?count-1:count);++i) {
            const auto a=pts[(i+count-1)%count], b=pts[i], d=pts[(i+1)%count], e=pts[(i+2)%count];
            if(kind!=1) {push(d);continue;}
            for(int j=1;j<=8;++j) {
                const double t=j/8.;
                push(.5*(2*b+(d-a)*t+(2*a-5*b+4*d-e)*t*t+(-a+3*b-3*d+e)*t*t*t));
            }
        }
    }
    double distance(double u,double v) const {
        if(kind==3)return std::max(rx,rz)-std::sqrt(sq(u-cx)+sq(v-cz));
        if(kind==4) {
            double x=std::abs((u-cx)*c+(v-cz)*s)-rx,z=std::abs((v-cz)*c-(u-cx)*s)-rz;
            return -std::sqrt(sq(std::max(0.,x))+sq(std::max(0.,z)))-std::min(0.,std::max(x,z));
        }
        double best=4.;bool in=false;
        for(auto &e:edges) {
            double x=u-e.x,z=v-e.z;
            if((z>=0)!=(z>=e.dz) && x<e.dx*z/e.dz) in=!in;
            double t=unit((x*e.dx+z*e.dz)*e.inv);
            best=std::min(best,sq(x-e.dx*t)+sq(z-e.dz*t));
        }
        return kind==2?width-std::sqrt(best):(in?1:-1)*std::sqrt(best);
    }
};
// Recompute distances from the actual zero crossings after CSG and noise.
// The signed contour is subpixel accurate. A forward and backward sweep
// propagates the nearest shore in the same normalized units on either axis.
void redistance(const Op &o) {
    if(!o.room(o.out.size()*sizeof(float)))return;
    Grid d(o.out.size(),4.f);
    const float dx=1.f/std::max(1,o.w-1),dz=1.f/std::max(1,o.h-1),diagonal=std::hypot(dx,dz);
    auto pass=[&](int step) {
        for(int z=step>0?0:o.h-1;z>=0&&z<o.h;z+=step) {
            if(o.stop.load())return;
            for(int x=step>0?0:o.w-1;x>=0&&x<o.w;x+=step) {
                const int k=z*o.w+x;
                auto near=[&](int i,float cost) {
                    float a=o.out[k], b=o.out[i];
                    if((a>=0)!=(b>=0))d[k]=std::min(d[k],cost*std::abs(a/(a-b)));
                    else d[k]=std::min(d[k],cost+d[i]);
                };
                if(x-step>=0&&x-step<o.w) near(k-step,dx);
                if(z-step>=0&&z-step<o.h) {
                    near(k-step*o.w,dz);
                    if(x>0)near(k-step*o.w-1,diagonal);
                    if(x+1<o.w)near(k-step*o.w+1,diagonal);
                }
            }
        }
    };
    pass(1);pass(-1);
    if(o.stop.load())return;
    for(size_t k=0;k<d.size();++k)if(d[k]<4)o.out[k]=std::copysign(d[k],o.out[k]);
}
struct Cell {
    double first=100,second=100,id=0;
    void check(double d,int i,int j,unsigned seed) {
        if(d<first){second=first;first=d;id=randomAt(i,j,seed+7349);}
        else if(d<second)second=d;
    }
};
Cell cells(double x,double z,unsigned seed,double jitter,int metric) {
    int a=int(std::floor(x)),b=int(std::floor(z));
    Cell hit;
    // A second ring can beat F2 near the corner of the central cell.
    for(int r=1;r<=2;++r) {
        if(r==2 && hit.second<=1+std::min({x-a,1-(x-a),z-b,1-(z-b)}))break;
        for(int j=b-r;j<=b+r;++j)for(int i=a-r;i<=a+r;++i) {
            if(r==2 && std::abs(i-a)<2 && std::abs(j-b)<2)continue;
            double dx=std::abs(i+.5+(randomAt(i,j,seed)-.5)*jitter-x);
            double dz=std::abs(j+.5+(randomAt(i,j,seed+443)-.5)*jitter-z);
            hit.check(metric==1?dx+dz:metric==2?std::max(dx,dz):std::sqrt(dx*dx+dz*dz),i,j,seed);
        }
    }
    return hit;
}
void crystal(const Op &o) {
    const double size=std::clamp(o.num("cellSize"),.125,4096.)/512;
    const double a=o.num("direction")*turn/360, c=std::cos(a),s=std::sin(a);
    const bool hex=!o.num("grid");
    const int steps=std::clamp(int(o.num("steps")),0,4096),field=int(o.num("field"));
    const double gap=unit(o.num("gap"))*.5, bevel=std::max(1e-6,unit(o.num("bevel"))*.5);
    const double variation=o.num("variation"),cut=o.num("cut");
    const unsigned seed=unsigned(int(o.num("seed")));
    auto input=o.get("sample");if(!input)input=o.src;
    o.map([&](int,int,int,double u,double v,double) {
        constexpr double h=.8660254037844386;
        double x=(c*(u-.5)+s*(v-.5))/size,z=(c*(v-.5)-s*(u-.5))/size;
        int j=int(std::round(hex?z/h:z)),i=int(std::round(x-(hex?(j&1)*.5:0)));
        double px=i+(hex?(j&1)*.5:0.),pz=hex?j*h:j;
        if(hex) {
            int b=j+(z>pz?1:-1),a=int(std::round(x-(b&1)*.5));
            double bx=a+(b&1)*.5,bz=b*h;
            if(sq(x-bx)+sq(z-bz)<sq(x-px)+sq(z-pz)) {px=bx;pz=bz;i=a;j=b;}
        }
        const double dx=std::abs(x-px),dz=std::abs(z-pz);
        const double margin=.5-std::max(dx,hex?.5*dx+h*dz:dz);
        const double top=ease((margin-gap)/bevel),id=randomAt(i,j,seed);
        if(field==1)return id;
        if(field==2)return 1-top;
        if(field==3)return top;
        double base=o.sample(input,.5+size*(c*px-s*pz),.5+size*(s*px+c*pz));
        if(steps>0)base=std::round(base*steps)/steps;
        return base+variation*(2*id-1)-cut*(1-top);
    });
}
}

bool landforms(const QString &type,const Op &o) {
    const unsigned seed=unsigned(int(o.num("seed")));
    const double scale=std::clamp(o.num("scale"),1.,4096.),freq=512./scale;
    const int field=int(o.num("field"));
    if(type=="shapes") {
        std::vector<Shape> shapes;
        bool rough=false;
        for(auto v:o.params.value("shapes").toArray()) {
            shapes.emplace_back(v.toObject());
            rough|=shapes.back().rough>0;
        }
        o.map([&](int,int,int,double u,double v,double){
            double d=-4,r=0,alpha=0;
            double noise=rough?(perlin2D(u*freq,v*freq,seed)-.5)*2:0;
            for(const auto &f:shapes) {
                double s=f.distance(u,v)+f.rough*noise;
                double a=(f.inside+f.outside>0?ease((s+f.outside)/(f.inside+f.outside)):double(s>=0))*f.opacity;
                if(!f.opacity)continue;
                switch(f.mode) {
                case 1: d=std::min(d,-s);alpha*=1-a;r*=1-a;break;
                case 2: d=std::min(d,s);alpha=std::min(alpha,a);r=std::min(r,a*f.rise);break;
                case 3: d=std::max(d,s);alpha=std::lerp(alpha,1.,a);r=std::lerp(r,f.rise,a);break;
                case 4: d=std::max(d,s);alpha=unit(alpha+a);r+=a*f.rise;break;
                case 5: d=std::min(d,-s);alpha=unit(alpha-a);r-=a*f.rise;break;
                default: d=std::max(d,s);alpha=std::max(alpha,a);r=std::max(r,a*f.rise);
                }
            }
            return field==1?alpha:field==2?1-alpha:field==3?d:field==4?1-ease(std::abs(d)*100):r;
        });
        if(field==3 && (rough||shapes.size()>1) && !o.stop.load())redistance(o);
    } else if(type=="shelf") {
        const double sea=o.sea+o.num("seaOffset"), rise=o.num("landRise"), shelf=o.num("shelfDepth"),deep=o.num("oceanDepth");
        const double w=std::max(1e-6,o.num("shelfWidth")),s=std::max(1e-6,o.num("slopeWidth")),l=std::max(1e-6,o.num("landWidth"));
        o.map([&](int,int,int,double,double,double d) {
            const double y=d>=0?rise*ease(d/l):d>=-w?-shelf*ease(-d/w):-std::lerp(shelf,deep,ease((-d-w)/s));
            return (sea+y-o.low)/std::max(1,o.high-o.low);
        });
    } else if(type=="crystallize")crystal(o);
    else if(type=="voronoi") {
        int levels=std::clamp(int(o.num("octaves")),1,8),metric=int(o.num("metric"));
        double jitter=unit(o.num("jitter")),gain=unit(o.num("persistence"));
        if(field>=0&&field<3 && o.out.size()>=65536) {
            // Share the bounded 4 MiB output + staging buffers with Perlin.
            // Restrict work per dispatch to keep rendering responsive.
            const int rows=std::max(1,(524288/levels)/o.w);
            bool success=true;
            for(int z=0;z<o.h && success;z+=rows) {
                if(o.stop.load())return true;
                const PerlinStrip strip{0,z,o.w,std::min(o.h-z,rows),512.f/std::max(1,o.w-1),
                    512.f/std::max(1,o.h-1),float(1/scale),2.f,float(gain),seed,uint32_t(levels)};
                success=computeVoronoi(strip,float(jitter),metric,field,o.out.data()+size_t(z)*o.w);
            }
            if(success)return true;
        }
        o.map([&](int,int,int,double u,double v,double) {
            double sum=0,total=0,g=1,f=freq;
            for(int j=0;j<levels;++j) {
                auto a=cells(u*f,v*f,seed+j*7919u,jitter,metric);
                sum+=g*(field==0?a.first:field==1?a.second:field==3?a.id:a.second-a.first);
                total+=g;g*=gain;f*=2;
            }
            return sum/total;
        });
    } else if(type=="linear_gradient") {
        auto pts=o.params.value("points").toArray();
        const auto a=pts.at(0).toArray(),b=pts.at(1).toArray();
        double x=a.at(0).toDouble(),z=a.at(1).toDouble(),dx=b.at(0).toDouble()-x,dz=b.at(1).toDouble()-z;
        const double m=o.num("repeat")/std::max(1e-10,dx*dx+dz*dz);
        const int boundary=int(o.num("boundary")),profile=int(o.num("profile"));
        o.map([&](int,int,int,double u,double v,double){
            double d=Op::wrap(((u-x)*dx+(v-z)*dz)*m,boundary);
            return profile==1?ease(d):profile==2?d*d:profile==3?1-sq(1-d):d;
        });
    } else {
        enum Kind { Ring,Volcano,Craters,Dunes,Fault,Ranges,Islands };
        static const QStringList ids{"ring","volcano","craters","dunes","fault","ranges","islands"};
        int kind=int(ids.indexOf(type));if(kind<0)return false;
        const double amp=o.num("amplitude"),warp=std::clamp(o.num("warp"),-512.,512.)/512;
        const double radius=std::clamp(o.num("radius"),.001,2.),cx=unit(o.num("centerX",.5)),cz=unit(o.num("centerZ",.5));
        const double angle=o.num("direction")*turn/360,c=std::cos(angle),s=std::sin(angle);
        const double rx=std::max(.0001,o.num("radiusX")),rz=std::max(.0001,o.num("radiusZ"));
        const double ring=unit(o.num("ring")),power=std::clamp(o.num("exponent"),.01,32.);
        const double mouth=std::clamp(o.num("mouth"),.01,.95),rim=o.num("rim"),skew=std::clamp(o.num("skew"),.01,.99);
        const double soft=std::max(.001,o.num("softness"));
        const bool rift=o.num("rift")!=0;
        o.map([&](int,int,int,double u,double v,double) {
            double x=(u-cx)*c+(v-cz)*s,z=(v-cz)*c-(u-cx)*s;
            if(kind==Ring) {
                double r=std::sqrt(sq(x/rx)+sq(z/rz));
                return std::pow(1-ease(std::abs(r-ring)/std::max(.001,r<ring?ring:1-ring)),power);
            }
            const double n=perlin2D(x*6,z*6,seed)-.5;
            z+=warp*(n*2+perlin2D(x*19,z*19,seed+7)-.5);
            if(kind==Volcano) {
                double d=std::sqrt(x*x+z*z)/radius;
                return amp*(d<mouth?.45+.55*ease(d/mouth):std::pow(1-unit((d-mouth)/(1-mouth)),1.8))
                    +rim*std::exp(-sq((d-mouth)/.05));
            }
            if(kind==Craters) {
                auto hit=cells(x*freq,z*freq,seed,.9,0);
                double d=hit.first/(.18+.3*hit.id);
                return .65-amp*.58*(1-ease(d))+rim*std::exp(-sq((d-1)/.18));
            }
            if(kind==Dunes) {
                double t=z*freq+.22*std::sin(x*freq*2);
                t-=std::floor(t);
                return amp*(t<skew?ease(t/skew):ease((1-t)/(1-skew)));
            }
            if(kind==Fault)return amp*ease(.5+((rift?std::abs(z)*freq-.2:z*freq)/soft));
            z+=std::sin(15*x+seed%12)*warp*2;
            if(kind==Ranges) {
                double t=std::abs(z)/radius;
                double spur=1-std::abs(std::sin((x+std::abs(z)*.8)*freq*3+2*n));
                return amp*unit((1-ease(t))*(1+.24*n)+.62*spur*(1-ease(t*.65))*ease(t*3.));
            }
            int i=int(std::round(x*freq));
            double d=std::sqrt(sq(x-i/freq)+sq(z+(randomAt(i,3,seed)-.5)*radius))/(radius*(.45+.6*randomAt(i,1,seed)));
            return amp*(1-ease(d))*(.9+.35*n);
        });
    }
    return true;
}
}
