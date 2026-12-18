#include "Heightmap.h"
#include "WorldCreation.h"
#include <QBuffer>
#include <QImage>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <QPointF>
#include <numeric>
#include "MemoryBudget.h"
#include <thread>

namespace wb {
namespace {
using Image = std::shared_ptr<const HeightmapData>;
using Field = std::vector<float>;
double smooth(double t) {
    t = std::clamp(t, 0., 1.);
    return t*t*(3-2*t);
}
double lattice(int x, int z, unsigned seed) {
    unsigned h = unsigned(x)*0x8da6b343u ^ unsigned(z)*0xd8163841u ^ seed;
    h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
    return double(h)/4294967295.;
}
double noise(double x, double z, unsigned seed) {
    int i = int(std::floor(x)), j = int(std::floor(z));
    double u = smooth(x-i), v = smooth(z-j);
    return std::lerp(std::lerp(lattice(i,j,seed),lattice(i+1,j,seed),u),
                     std::lerp(lattice(i,j+1,seed),lattice(i+1,j+1,seed),u),v);
}
const QStringList channelNames{"output_wetness","output_erosion","output_sediment","output_rockiness","output_riverbank"};
QJsonArray catalog() {
    QJsonArray result;
    auto add = [&](const char *type, const char *name, QJsonArray ports, QJsonObject p = {}) {
        result.append(QJsonObject{{"type",type},{"name",name},{"inputs",ports},{"parameters",p}});
    };
    add("grayscale","原始灰度图",{});
    add("ridge","山脊噪声",{},{{"seed",42},{"scale",140},{"octaves",6},{"warp",32}});
    add("fractal","分形噪声",{},{{"seed",17},{"scale",90},{"octaves",5},{"warp",16}});
    add("radial","圆形衰减",{},{{"radius",.46},{"centerX",.5},{"centerZ",.5}});
    add("divide","区域分界",{},{{"centerX",.5},{"feather",.25},{"warp",24},{"seed",42}});
    add("valley","曲流河谷",{},{{"radius",.23},{"centerX",.5},{"warp",65},{"seed",8}});
    const QJsonArray points{QJsonArray{.18,.05},QJsonArray{.65,.38},QJsonArray{.34,.68},QJsonArray{.7,.95}};
    add("spline","样条范围",{},{{"points",points},{"radius",.075},{"softness",.8}});
    add("river","样条河流",{"value","mask"},{{"points",points},{"radius",.042},{"softness",.72},{"level",.08}});
    add("crest","样条山脊",{"value","mask"},{{"points",points},{"radius",.14},{"softness",1},{"strength",.35}});
    add("basin","盆地",{"value","mask"},{{"centerX",.5},{"centerZ",.5},{"radius",.25},{"strength",.23}});
    add("flow","汇流分析",{"value"},{{"strength",1}});
    add("deposit","泥沙沉积",{"value","guide","mask"},{{"strength",.035}});
    add("escarpment","倾斜岩层与断崖",{"value","mask"},{{"dip",7},{"strike",35},{"bands",20},{"strength",.74},{"falloff",.45},{"relief",.023},{"seed",41}});
    add("sharpen","刀锋山脊",{"value","mask"},{{"radius",6},{"strength",1.25}});
    add("scree","崖脚碎石坡",{"value","mask"},{{"radius",12},{"strength",.63},{"talus",.95},{"seed",51}});
    add("displace","位移扭曲",{"value","guide"},{{"distance",32},{"direction",30}});
    add("weather","热力风化",{"value","mask"},{{"iterations",6},{"talus",.012},{"strength",.55}});
    add("erode","流水侵蚀",{"value","mask"},{{"iterations",4},{"strength",.45}});
    add("screen","滤色叠加",{"a","b"},{{"strength",1}});
    add("terrace","阶地",{"value","mask"},{{"steps",9},{"softness",.25}});
    add("blur","平滑",{"value"},{{"radius",2}});
    add("gradient","坡面蒙版",{"value"},{{"amplitude",25}});
    add("invert","反相",{"value"});
    add("subtract","相减",{"a","b"},{{"a",1},{"b",0}});
    for (auto row : pcgNodeCatalog())
        if (QStringList{"constant","add","multiply","min","max","mix","range","curve","remap","clamp"}.contains(row.toObject()["type"].toString()))
            result.append(row);
    add("output_height","高度输出",{"value"});
    add("output_wetness","湿度输出",{"value"});
    add("output_erosion","侵蚀量输出",{"value"});
    add("output_sediment","沉积量输出",{"value"});
    add("output_rockiness","裸岩输出",{"value"});
    add("output_riverbank","河岸权重输出",{"value"});
    add("output_region","区域权重输出",{"value"});
    return result;
}
// Evaluate one raster at a time, discarding intermediate fields after their last consumer.
struct Raster {
    Image source;
    int w,h;
    const std::atomic_bool &stop;
    QString error;
    QHash<QString,QJsonObject> specs, nodes;
    QHash<QString,QHash<QString,QString>> inputs;
    QHash<QString,int> uses, marks;
    QHash<QString,std::shared_ptr<Field>> fields;
    QString height, region;
    QStringList order;
    std::array<QString,5> channels{};
    TerrainProgress progress;
    bool fail(QString reason) { error=reason; return false; }
    bool visit(const QString &id) {
        if (marks.value(id)==2) return true;
        if (marks.value(id)==1) return fail("地形图存在循环");
        marks[id]=1;
        for (const auto &key:inputs.value(id)) if (!visit(key)) return false;
        marks[id]=2;
        order.append(id);
        return true;
    }
    bool prepare(const QJsonObject &g) {
        auto ns=g["nodes"].toArray(), cs=g["connections"].toArray();
        if (ns.isEmpty() || ns.size()>64 || cs.size()>192) return fail("地形图支持 1–64 个节点");
        for (auto v:terrainCatalog()) specs.insert(v.toObject()["type"].toString(),v.toObject());
        for (auto v:ns) {
            auto n=v.toObject();
            auto id=n["id"].toString(), t=n["type"].toString();
            if (id.isEmpty() || nodes.contains(id) || !specs.contains(t)) return fail("地形节点无效");
            auto params=n["parameters"].toObject();
            if(params.contains("points")) {
                auto pts=params.take("points").toArray();
                if(pts.size()<2 || pts.size()>64) return fail("样条需要 2 至 64 个控制点");
                for(auto pt:pts) {
                    if(pt.toArray().size()!=2) return fail("无效的样条点");
                    for(auto c:pt.toArray()) if(!c.isDouble() || c.toDouble()<0 || c.toDouble()>1) return fail("样条坐标须在 0 至 1 之间");
                }
            }
            for(auto value:params) if(!value.isDouble() || std::abs(value.toDouble())>1e7) return fail("地形参数超出范围");
            if(auto k=channelNames.indexOf(t);k>=0) {
                if(!channels[k].isEmpty())return fail("同一地形通道只能有一个输出");
                channels[k]=id;
            }
            nodes[id]=n;
            if (t=="output_height" || t=="output_region") {
                auto &slot=t=="output_height"?height:region;
                if (!slot.isEmpty()) return fail("每种输出只能保留一个");
                slot=id;
            }
        }
        for (auto v:cs) {
            auto c=v.toObject();
            auto a=c["fromNode"].toString(), b=c["toNode"].toString(), p=c["toPort"].toString();
            if (!nodes.contains(a) || !nodes.contains(b) || c["fromPort"]!="value" ||
                nodes.value(a)["type"].toString().startsWith("output_") || inputs[b].contains(p) ||
                !specs.value(nodes.value(b)["type"].toString())["inputs"].toArray().contains(p))
                return fail("地形连线无效");
            inputs[b][p]=a;
            ++uses[a];
        }
        for (auto id:nodes.keys()) if (!visit(id)) return false;
        if (height.isEmpty()) return fail("请保留一个高度输出");
        return true;
    }
    bool run(const QString &target, const QString &second={},bool build=false) {
        QSet<QString> needed{target,second};
        if(build) for(auto &c:channels) if(!c.isEmpty()) needed.insert(c);
        for (auto it=order.crbegin();it!=order.crend();++it)
            if (needed.contains(*it)) for (auto id:inputs.value(*it)) needed.insert(id);
        uses.clear();
        for(auto &id:needed) for(auto &dep:inputs.value(id))++uses[dep];
        const auto keep=[&](const QString &key){return key==target || key==second ||
            (build && std::find(channels.begin(),channels.end(),key)!=channels.end());};
        const uint64_t budget=std::min<uint64_t>(12ull<<30,terrainMemoryBudget(physicalMemoryBytes(),45));
        int done=0;
        for (const auto &id:order) {
            if (!needed.contains(id)) continue;
            if (stop.load()) return false;
            auto n=nodes.value(id);
            auto op=n["type"].toString();
            if(progress)progress(3+88*done++/std::max(1,int(needed.size())),specs.value(op)["name"].toString());
            auto p=specs.value(op)["parameters"].toObject(), values=n["parameters"].toObject();
            for (auto it=values.begin();it!=values.end();++it) p[it.key()]=it.value();
            auto num=[&](const char *k){return p.value(k).toDouble();};
            auto get=[&](const char *k){return fields.value(inputs.value(id).value(k)).get();};
            auto a=get("a"), b=get("b"), t=get("t"), v=get("value");
            // Output nodes are identity references. Keep the input shared instead of
            // copying a GiB for every terminal at 16K.
            if(op.startsWith("output_") && v) {
                fields.insert(id,fields.value(inputs.value(id).value("value")));
                for(auto dep:inputs.value(id)) if(--uses[dep]==0&&!keep(dep))fields.remove(dep);
                continue;
            }
            QSet<const Field*> live;
            for(const auto &f:std::as_const(fields))live.insert(f.get());
            const auto bytes=uint64_t(w)*h*sizeof(float);
            if(bytes*(live.size()+1)>budget)return fail("地形工作内存不足，请减少并行分支或降低构建分辨率");
            auto result=std::make_shared<Field>(w*h);
            auto guide=get("guide"), mask=get("mask");
            if ((op=="erode" || op=="weather") && v) {
                if (bytes*(live.size()+4)>budget) return fail("自然化缓存超出预算");
                *result=*v;
                Field delta(w*h), water(w*h), flow(w*h);
                const bool erosion=op=="erode";
                const double strength=std::clamp(num("strength"),0.,1.);
                const double threshold=std::max(0.,num("talus"))*512/std::max(w,h);
                for(int pass=0;pass<std::clamp(int(num("iterations")),1,32);++pass) {
                    std::fill(delta.begin(),delta.end(),0.f);
                    std::fill(water.begin(),water.end(),1.f);
                    // Route rainfall down the steepest neighbour. Use separate buffers so
                    // traversing the grid in the opposite direction produces the same flow.
                    for(int step=0;step<(erosion?6:1);++step) {
                        std::fill(flow.begin(),flow.end(),0.f);
                        for(int z=0;z<h;++z) {
                            if(stop.load()) return false;
                            for(int x=0;x<w;++x) {
                                int k=z*w+x, down=k;
                                for(int j:{x?k-1:k,x+1<w?k+1:k,z?k-w:k,z+1<h?k+w:k})
                                    if((*result)[j]<(*result)[down]) down=j;
                                if(down==k) continue;
                                double slope=(*result)[k]-(*result)[down];
                                double amount=erosion?std::min(.09*slope,.008*std::sqrt(water[k])*slope):
                                    .24*std::max(0.,slope-threshold);
                                if(mask) amount*=std::clamp((*mask)[k],0.f,1.f);
                                amount*=strength;
                                delta[k]-=float(amount);
                                delta[down]+=float(amount*(erosion?.25:1.));
                                flow[down]+=water[k];
                            }
                        }
                        water.swap(flow);
                    }
                    for(size_t k=0;k<delta.size();++k) (*result)[k]+=delta[k];
                }
                fields.insert(id,result);
                for(auto dep:inputs.value(id)) if(--uses[dep]==0 && !keep(dep)) fields.remove(dep);
                continue;
            }
            if(op=="flow" && v) {
                // D8 drainage, from sources to sinks in topological order.
                if(bytes*(live.size()+4)>budget)return fail("汇流缓存超出预算");
                std::vector<int> down(w*h,-1),queue;
                std::vector<unsigned char> incoming(w*h);
                queue.reserve(w*h);
                std::fill(result->begin(),result->end(),1.f);
                for(int z=0;z<h;++z) {
                    if(stop.load())return false;
                    for(int x=0;x<w;++x) {
                        const int k=z*w+x;
                        float best=0;
                        for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx) {
                            if(x+dx<0||x+dx>=w||z+dz<0||z+dz>=h)continue;
                            int j=k+dz*w+dx;
                            float fall=((*v)[k]-(*v)[j])*(dx&&dz?.707107f:1.f);
                            if(fall>best){best=fall;down[k]=j;}
                        }
                        if(down[k]>=0)++incoming[down[k]];
                    }
                }
                for(int k=0;k<w*h;++k)if(!incoming[k])queue.push_back(k);
                for(size_t j=0;j<queue.size();++j) {
                    if((j&16383)==0 && stop.load())return false;
                    int k=queue[j],d=down[k];
                    if(d>=0){(*result)[d]+=(*result)[k];if(!--incoming[d])queue.push_back(d);}
                    (*result)[k]=float(std::clamp(std::log((*result)[k])*num("strength")/std::log(double(std::max(2,w*h))),0.,1.));
                }
                fields.insert(id,result);
                for(auto dep:inputs.value(id))if(--uses[dep]==0 && !keep(dep))fields.remove(dep);
                continue;
            }
            const bool path=op=="spline"||op=="river"||op=="crest";
            if(path) {
                // Catmull-Rom polyline rasterized only within its feather radius.
                auto pts=p["points"].toArray();
                auto point=[&](int k){
                    auto pair=pts.at(std::clamp(k,0,int(pts.size())-1)).toArray();
                    return QPointF(pair.at(0).toDouble(),pair.at(1).toDouble());
                };
                double radius=std::clamp(num("radius"),.001,1.);
                double soft=std::clamp(num("softness"),.001,1.);
                auto last=point(0);
                for(int j=0;j+1<pts.size();++j) {
                    auto a=point(j-1),b=point(j),c=point(j+1),d=point(j+2);
                    for(int k=1;k<=16;++k) {
                        double t=k/16.;
                        auto end=b+.5*t*(c-a+t*(2*a-5*b+4*c-d+t*(3*(b-c)+d-a)));
                        auto vec=end-last;
                        double denom=std::max(1e-15,QPointF::dotProduct(vec,vec));
                        int x0=std::max(0,int((std::min(last.x(),end.x())-radius)*(w-1)));
                        int x1=std::min(w-1,int((std::max(last.x(),end.x())+radius)*(w-1))+1);
                        int z0=std::max(0,int((std::min(last.y(),end.y())-radius)*(h-1)));
                        int z1=std::min(h-1,int((std::max(last.y(),end.y())+radius)*(h-1))+1);
                        for(int z=z0;z<=z1;++z) {
                            if(stop.load())return false;
                            for(int x=x0;x<=x1;++x) {
                                auto offset=QPointF(x/double(std::max(1,w-1)),z/double(std::max(1,h-1)))-last;
                                offset-=std::clamp(QPointF::dotProduct(offset,vec)/denom,0.,1.)*vec;
                                double dist=std::sqrt(QPointF::dotProduct(offset,offset));
                                auto &r=(*result)[z*w+x];
                                r=std::max(r,float(smooth((1-dist/radius)/soft)));
                            }
                        }
                        last=end;
                    }
                }
            }
            const double level=num("level"),strength=num("strength");
            unsigned seed=unsigned(int(num("seed")));
            double scale=std::max(1.,num("scale")), warp=std::clamp(num("warp"),-4096.,4096.);
            int layers=std::clamp(int(num("octaves")),1,10);
            double radius=std::max(.0001,num("radius")), cx=num("centerX"), cz=num("centerZ");
            double steps=std::clamp(num("steps"),1.,256.), softness=std::clamp(num("softness"),.001,1.);
            double av=num("a"),bv=num("b"),tv=num("t"),def=num("value"),lo=num("min"),hi=num("max");
            double exponent=std::clamp(num("exponent"),.01,100.), feather=std::max(.0001,num("feather"));
            auto sample=[&](int x,int z){return v?double((*v)[std::clamp(z,0,h-1)*w+std::clamp(x,0,w-1)]):def;};
            const double angle=num("strike")*.017453292519943;
            const double tilt=std::tan(std::clamp(num("dip"),-80.,80.)*.017453292519943);
            const double ax=tilt*std::cos(angle),az=tilt*std::sin(angle);
            const double bands=std::clamp(num("bands"),1.,256.),relief=num("relief"),cut=num("falloff");
            const int span=int(std::clamp(std::round(radius*std::max(w,h)/512.),1.,1024.));
            const double talus=num("talus"),amp=num("amplitude");
            const bool isWall=op=="escarpment",isScree=op=="scree",isSharp=op=="sharpen";
            const bool isSource=op=="grayscale",isGradient=op=="gradient";
            // Each row writes a disjoint slice. Sample neighbouring rows from the
            // full upstream field, including across project chunk boundaries.
            std::atomic_int cursor{0};
            auto rows=[&]{
              for(;;) {
                int z=cursor.fetch_add(1);
                if(z>=h || stop.load())return;
                for (int x=0;x<w;++x) {
                    int k=z*w+x;
                    double u=double(x)/std::max(1,w-1), q=double(z)/std::max(1,h-1);
                    double X=u*512, Z=q*512, r=v?(*v)[k]:def, A=a?(*a)[k]:av,B=b?(*b)[k]:bv;
                    if(isSource) r=source?source->sample(u,q):0;
                    else if(isGradient) r=std::hypot(sample(x+1,z)-sample(x-1,z),sample(x,z+1)-sample(x,z-1))*.5*amp;
                    else if(isWall) {
                        double slope=std::hypot(sample(x+1,z)-sample(x-1,z),sample(x,z+1)-sample(x,z-1))*.5*std::max(w,h);
                        double cliff=smooth((slope-cut)/std::max(.01,cut));
                        double phase=(r+ax*u+az*q)*bands+.16*noise(X*.24,Z*.24,seed);
                        double f=phase-std::floor(phase);
                        double seams=smooth((f-.39)/.22)-f;
                        double flute=noise(X*.83,Z*.83,seed+3)-.5;
                        r+=cliff*(strength*seams/bands+relief*flute);
                    } else if(isSharp || isScree) {
                        double l=sample(x-span,z),a1=sample(x+span,z),b1=sample(x,z-span),c1=sample(x,z+span);
                        if(isSharp)r+=strength*std::max(0.,r-(l+a1+b1+c1)*.25);
                        else {
                            double excess=std::max({l,a1,b1,c1})-r-talus*span/std::max(w,h);
                            r+=strength*std::max(0.,excess)*(.8+.4*noise(X*1.6,Z*1.6,seed));
                        }
                    } else if(op=="spline") r=(*result)[k];
                    else if(op=="river") r=std::lerp(r,std::min(r,level),double((*result)[k]));
                    else if(op=="crest") r+=strength*(*result)[k];
                    else if(op=="basin") r-=strength*(1-smooth(std::hypot(u-cx,q-cz)/radius));
                    else if(op=="deposit") {
                        double slope=std::hypot(sample(x+1,z)-sample(x-1,z),sample(x,z+1)-sample(x,z-1))*std::max(w,h);
                        r+=strength*(guide?std::clamp((*guide)[k],0.f,1.f):1.f)/(1+slope);
                    }
                    else if (op=="fractal" || op=="ridge") {
                        double dx=X+warp*(noise(X/94,Z/94,seed+9)-.5)*2;
                        double dz=Z+warp*(noise(X/94,Z/94,seed+11)-.5)*2;
                        double gain=1,total=0,f=1/scale,prev=1;
                        r=0;
                        for (int i=0;i<layers;++i) {
                            double y=noise(dx*f,dz*f,seed+i*7919u);
                            if (op=="ridge") {
                                y=1-std::abs(2*y-1);
                                y=y*y*prev;
                                prev=std::clamp(y*2.2,.25,1.);
                            }
                            r+=gain*y; total+=gain; gain*=.51; f*=2.07;
                        }
                        r/=total;
                    } else if (op=="radial") r=1-smooth(std::hypot(u-cx,q-cz)/radius);
                    else if (op=="divide" || op=="valley") {
                        double d=u-cx+warp/512*(noise(0,Z/140,seed)*2-1+.25*(noise(1,Z/42,seed)-.5));
                        r=op=="divide"?smooth(.5+d/feather):smooth(std::abs(d)/radius);
                    } else if (op=="displace" && guide) {
                        double angle=num("direction")*.01745329252;
                        double offset=(std::clamp(double((*guide)[k]),0.,1.)-.5)*std::clamp(num("distance"),-4096.,4096.)/256.;
                        double px=x+offset*w*std::cos(angle), pz=z+offset*h*std::sin(angle);
                        int i=int(std::floor(px)),j=int(std::floor(pz));
                        r=std::lerp(std::lerp(sample(i,j),sample(i+1,j),px-i),
                                    std::lerp(sample(i,j+1),sample(i+1,j+1),px-i),pz-j);
                    } else if (op=="screen") r=std::lerp(A,1-(1-A)*(1-B),std::clamp(num("strength"),0.,1.));
                    else if (op=="invert") r=1-r;
                    else if (op=="terrace") {
                        double level=std::floor(r*steps);
                        r=(level+smooth((r*steps-level-.5)/softness+.5))/steps;
                    }
                    else if (op=="blur") {
                        int d=std::clamp(int(radius),1,8);
                        r=0;
                        for(int i=-d;i<=d;++i) r+=sample(x+i,z)+sample(x,z+i);
                        r/=2*(2*d+1);
                    } else if (op=="add") r=A+B;
                    else if (op=="subtract") r=A-B;
                    else if (op=="multiply") r=A*B;
                    else if (op=="min") r=std::min(A,B);
                    else if (op=="max") r=std::max(A,B);
                    else if (op=="mix") r=std::lerp(A,B,std::clamp(t?double((*t)[k]):tv,0.,1.));
                    else if (op=="curve") r=std::pow(std::clamp(r,0.,1.),exponent);
                    else if (op=="range") r=std::clamp(std::min(r-lo,hi-r)/feather,0.,1.);
                    else if (op=="clamp") r=std::clamp(r,lo,std::max(lo,hi));
                    else if (op=="remap") {
                        double d=num("inMax")-num("inMin");
                        r=std::lerp(num("outMin"),num("outMax"),std::abs(d)<1e-9?0.:(r-num("inMin"))/d);
                    }
                    if(mask && v) r=std::lerp(double((*v)[k]),r,std::clamp(double((*mask)[k]),0.,1.));
                    (*result)[k]=float(std::clamp(r,-1e8,1e8));
                }
              }
            };
            {
                std::vector<std::jthread> jobs;
                if(w*h>=1024*1024)
                    for(unsigned k=1;k<std::min(10u,std::thread::hardware_concurrency());++k)jobs.emplace_back(rows);
                rows();
            }
            if(stop.load())return false;
            fields.insert(id,result);
            for (auto dep:inputs.value(id)) if (--uses[dep]==0 && !keep(dep)) fields.remove(dep);
        }
        return fields.contains(target);
    }
    Image image(const QString &id) const {
        auto field=fields.value(id);
        if (!field) return {};
        auto result=std::make_shared<HeightmapData>();
        result->width=w; result->depth=h;
        result->values.reserve(field->size());
        for (auto f:*field) {
            if((result->values.size()&65535)==0 && stop.load())return {};
            result->values.push_back(uint16_t(std::lround(std::clamp(double(f),0.,1.)*65535)));
        }
        result->buildBounds();
        return result;
    }
};
}
QJsonArray terrainCatalog() { static const auto entries=catalog(); return entries; }

QJsonObject terrainRecipe(const TerrainInstance &i,int style) {
    if (!style && !i.recipe.isEmpty()) {
        auto copy=i.recipe;
        copy["id"]=i.id;
        return copy;
    }
    PcgGraph g;
    g.id=i.id;
    g.name=i.name;
    auto node=[&](QString id,QString op,int x,int y,QJsonObject p={}) {
        p["uiX"]=x; p["uiY"]=y;
        g.nodes.push_back({id,op,p});
    };
    auto link=[&](QString a, QString b, QString port="value"){g.connections.push_back({a,"value",b,port});};
    if (!style) {
        node("source","grayscale",40,60);
        node("height","output_height",330,60);
        link("source","height");
    } else {
        node("mountains","ridge",24,24);
        node("valley","valley",24,148,{{"centerX",style==3?.74:.5},{"radius",.21}});
        node("alpine","multiply",288,48);
        link("mountains","alpine","a"); link("valley","alpine","b");
        QString last="alpine";
        int pos=560;
        if (style!=1) {
            node("strata","fractal",24,308);
            node("steps","terrace",288,308);
            node("gorge","valley",288,430,{{"centerX",style==3?.24:.5},{"radius",.15},{"warp",46}});
            node("canyon","multiply",560,320);
            link("strata","steps"); link("steps","canyon","a"); link("gorge","canyon","b");
            last="canyon"; pos=832;
            if (style==3) {
                node("border","divide",560,520);
                node("blend","mix",832,144);
                node("region","output_region",832,520);
                link("canyon","blend","a"); link("alpine","blend","b"); link("border","blend","t");
                link("border","region"); last="blend"; pos=1096;
            } else {
                g.nodes.erase(g.nodes.begin(),g.nodes.begin()+3);
                g.connections.erase(g.connections.begin(),g.connections.begin()+2);
            }
        }
        node("height","output_height",pos,style==2?320:72);
        link(last,"height");
    }
    return g.toJson();
}
bool validateDraft(const QJsonObject &g,QString &error) {
    std::atomic_bool stop{false};
    Raster r{{},1,1,stop};
    if(r.prepare(g))return true;
    error=r.error; return false;
}
bool bakeTerrain(TerrainInstance &i,const QJsonObject &g, QString &error,const std::atomic_bool &stop,
                 int edge,const TerrainProgress &progress) {
    auto source=i.original?i.original:i.image;
    int w=i.image?i.image->width:512,h=i.image?i.image->depth:512;
    if(edge>0) {
        double scale=double(std::clamp(edge,2,MaxHeightmapEdge))/std::max(w,h);
        w=std::max(1,int(std::round(w*scale)));h=std::max(1,int(std::round(h*scale)));
    }
    if(progress)progress(1,QString("准备 %1 × %2 高度与通道").arg(w).arg(h));
    Raster r{source,w,h,stop};
    if (!r.prepare(g)) {error=r.error;return false;}
    r.progress=progress;
    bool extra=false;
    for(auto &ch:r.channels)if(!ch.isEmpty()) {
        extra=true;
        if(!r.inputs.value(ch).contains("value")) {error="请连接所有地形通道输出";return false;}
    }
    auto input=r.inputs.value(r.height).value("value");
    if (input.isEmpty() || (!r.region.isEmpty() && !r.inputs.value(r.region).contains("value"))) {
        error="请连接高度及区域输出";return false;
    }
    auto evaluation=[](QJsonObject recipe) {
        QJsonArray nodes;
        for (auto value:recipe["nodes"].toArray()) {
            auto node=value.toObject(), params=node["parameters"].toObject();
            params.remove("uiX"); params.remove("uiY");
            node["parameters"]=params;
            nodes.append(node);
        }
        recipe["nodes"]=nodes;
        return recipe;
    };
    if (!progress && !edge && i.image && !stop.load() && evaluation(g)==evaluation(terrainRecipe(i))) {
        i.recipe=g; i.draft={};
        return true;
    }
    if (stop.load()) return false;
    Image image,region;
    if (!extra && source && w==source->width && h==source->depth && r.nodes.value(input)["type"]=="grayscale" && r.region.isEmpty()) image=source;
    else {
        if (size_t(w)*h>size_t(MaxHeightmapEdge)*MaxHeightmapEdge) {error="生成上限为 16384² 像素，原图保持不变";return false;}
        if (!r.run(r.height,r.region,true)) {error=r.error;return false;}
        if(progress)progress(93,"写入高度与区域通道");
        image=r.image(r.height);region=r.image(r.region);
    }
    if (stop.load()) return false;
    decltype(i.channels) channels{};
    for(size_t k=0;k<channels.size();++k) {
        if(!r.channels[k].isEmpty())channels[k]=r.image(r.channels[k]);
        if(stop.load())return false;
    }
    if(source && image && *source==*image) image=source;
    i.channels=std::move(channels);
    i.recipe=g;
    i.draft={};
    i.original=source;
    i.image=image; i.region=region;
    return true;
}
Image previewHeight(const TerrainInstance &i,const QJsonObject &g,const QString &node,
                    double split,const std::atomic_bool &stop,int edge) {
    edge=std::clamp(edge,32,512);
    Raster r{i.original?i.original:i.image,edge,edge,stop};
    if(!r.prepare(g)) return {};
    const auto target=node.isEmpty()?r.height:node;
    if(!r.nodes.contains(target)) return {};
    const auto compare=split>=0?r.inputs.value(target).value("value"):QString();
    if(!r.run(target,compare) || stop.load()) return {};
    if(!compare.isEmpty()) {
        auto &dst=*r.fields[target];
        const auto &src=*r.fields[compare];
        for(int z=0;z<r.h;++z)
            for(int x=0;x<std::clamp(split,0.,1.)*r.w;++x) dst[z*r.w+x]=src[z*r.w+x];
    }
    return r.image(target);
}
QString terrainPreview(const TerrainInstance &i,const QString &id,const std::atomic_bool &stop) {
    Raster r{i.original?i.original:i.image,192,192,stop};
    if (!r.prepare(i.draft.isEmpty()?terrainRecipe(i):i.draft) || !r.run(id)) return {};
    QImage preview(r.w,r.h,QImage::Format_Grayscale8);
    auto field=r.fields.value(id);
    for (int z=0;z<r.h;++z) for (int x=0;x<r.w;++x)
        preview.scanLine(z)[x]=uchar(255*std::clamp((*field)[z*r.w+x],0.f,1.f));
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    preview.save(&buffer,"PNG");
    return "data:image/png;base64,"+QString::fromLatin1(buffer.data().toBase64());
}
std::array<double,5> terrainChannelsAt(const std::vector<TerrainInstance> &instances,int x,int z,const QString &source) {
    std::array<double,5> values{};
    for(auto &i:instances) {
        if(i.libraryOnly || !i.enabled || (!source.isEmpty() && i.id!=source))continue;
        double y,u,v,alpha;
        if(i.surface(x,z,y,u,v,alpha))
            for(size_t k=0;k<values.size();++k)
                if(i.channels[k])values[k]=std::lerp(values[k],i.channels[k]->sample(u,v),alpha);
    }
    return values;
}
double regionAt(const std::vector<TerrainInstance> &instances,int x,int z,const QString &source) {
    double result=0;
    for (const auto &i:instances) {
        if (i.libraryOnly || !i.region || (!source.isEmpty() && i.id!=source)) continue;
        double y,u,v,alpha;
        if (i.surface(x,z,y,u,v,alpha)) result=std::lerp(result,i.region->sample(u,v),alpha);
    }
    return result;
}
} // namespace wb
