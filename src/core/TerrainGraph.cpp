#include "Heightmap.h"
#include "WorldCreation.h"
#include <QBuffer>
#include <QImage>
#include <QSet>
#include <algorithm>
#include <cmath>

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
            for (auto value:n["parameters"].toObject())
                if (!value.isDouble() || std::abs(value.toDouble())>1e7) return fail("地形参数超出范围");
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
    bool run(const QString &target, const QString &second={}) {
        QSet<QString> needed{target,second};
        for (auto it=order.crbegin();it!=order.crend();++it)
            if (needed.contains(*it)) for (auto id:inputs.value(*it)) needed.insert(id);
        for (const auto &id:order) {
            if (!needed.contains(id)) continue;
            if (stop.load()) return false;
            auto n=nodes.value(id);
            auto op=n["type"].toString();
            auto p=specs.value(op)["parameters"].toObject(), values=n["parameters"].toObject();
            for (auto it=values.begin();it!=values.end();++it) p[it.key()]=it.value();
            auto num=[&](const char *k){return p.value(k).toDouble();};
            auto get=[&](const char *k){return fields.value(inputs.value(id).value(k)).get();};
            auto a=get("a"), b=get("b"), t=get("t"), v=get("value");
            if (size_t(w)*h*(fields.size()+1)>48u*1024*1024) return fail("中间结果超过 192 MiB，请减少并行分支或降低分辨率");
            auto result=std::make_shared<Field>(w*h);
            auto guide=get("guide"), mask=get("mask");
            if ((op=="erode" || op=="weather") && v) {
                if (size_t(w)*h*(fields.size()+4)>48u*1024*1024) return fail("自然化缓存超出预算");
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
                for(auto dep:inputs.value(id)) if(--uses[dep]==0 && dep!=target && dep!=second) fields.remove(dep);
                continue;
            }
            unsigned seed=unsigned(int(num("seed")));
            double scale=std::max(1.,num("scale")), warp=std::clamp(num("warp"),-4096.,4096.);
            int layers=std::clamp(int(num("octaves")),1,10);
            double radius=std::max(.0001,num("radius")), cx=num("centerX"), cz=num("centerZ");
            double steps=std::clamp(num("steps"),1.,256.), softness=std::clamp(num("softness"),.001,1.);
            double av=num("a"),bv=num("b"),tv=num("t"),def=num("value"),lo=num("min"),hi=num("max");
            double exponent=std::clamp(num("exponent"),.01,100.), feather=std::max(.0001,num("feather"));
            auto sample=[&](int x,int z){return v?double((*v)[std::clamp(z,0,h-1)*w+std::clamp(x,0,w-1)]):def;};
            for (int z=0;z<h;++z) {
                if (stop.load()) return false;
                for (int x=0;x<w;++x) {
                    int k=z*w+x;
                    double u=double(x)/std::max(1,w-1), q=double(z)/std::max(1,h-1);
                    double X=u*512, Z=q*512, r=v?(*v)[k]:def, A=a?(*a)[k]:av,B=b?(*b)[k]:bv;
                    if (op=="grayscale") r=source?source->sample(u,q):0;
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
                    } else if (op=="gradient") r=std::hypot(sample(x+1,z)-sample(x-1,z),sample(x,z+1)-sample(x,z-1))*.5*num("amplitude");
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
            fields.insert(id,result);
            for (auto dep:inputs.value(id)) if (--uses[dep]==0 && dep!=target && dep!=second) fields.remove(dep);
        }
        return fields.contains(target);
    }
    Image image(const QString &id) const {
        auto field=fields.value(id);
        if (!field) return {};
        auto result=std::make_shared<HeightmapData>();
        result->width=w; result->depth=h;
        result->values.reserve(field->size());
        for (auto f:*field) result->values.push_back(uint16_t(std::lround(std::clamp(double(f),0.,1.)*65535)));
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
bool bakeTerrain(TerrainInstance &i,const QJsonObject &g, QString &error,const std::atomic_bool &stop) {
    auto source=i.original?i.original:i.image;
    const int w=i.image?i.image->width:512,h=i.image?i.image->depth:512;
    Raster r{source,w,h,stop};
    if (!r.prepare(g)) {error=r.error;return false;}
    auto input=r.inputs.value(r.height).value("value");
    if (input.isEmpty() || (!r.region.isEmpty() && !r.inputs.value(r.region).contains("value"))) {
        if (!i.image || stop.load()) {error="请连接高度及区域输出";return false;}
        i.recipe=g; // Keep the last successful bake while the user rewires a terminal.
        return true;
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
    if (i.image && !stop.load() && evaluation(g)==evaluation(terrainRecipe(i))) {
        i.recipe=g;
        return true;
    }
    if (stop.load()) return false;
    Image image,region;
    if (source && r.nodes.value(input)["type"]=="grayscale" && r.region.isEmpty()) image=source;
    else {
        if (size_t(w)*h>2048u*2048) {error="生成上限为 419 万像素，原图保持不变";return false;}
        if (!r.run(r.height,r.region)) {error=r.error;return false;}
        image=r.image(r.height);region=r.image(r.region);
    }
    if (stop.load()) return false;
    i.recipe=g;
    i.original=source;
    i.image=image; i.region=region;
    return true;
}
Image previewHeight(const TerrainInstance &i,const QJsonObject &g,const QString &node,
                    double split,const std::atomic_bool &stop) {
    Raster r{i.original?i.original:i.image,192,192,stop};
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
    if (!r.prepare(terrainRecipe(i)) || !r.run(id)) return {};
    QImage preview(r.w,r.h,QImage::Format_Grayscale8);
    auto field=r.fields.value(id);
    for (int z=0;z<r.h;++z) for (int x=0;x<r.w;++x)
        preview.scanLine(z)[x]=uchar(255*std::clamp((*field)[z*r.w+x],0.f,1.f));
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    preview.save(&buffer,"PNG");
    return "data:image/png;base64,"+QString::fromLatin1(buffer.data().toBase64());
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
