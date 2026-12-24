#include "WorldCreation.h"
#include "StructureModel.h"
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace wb {
QMatrix4x4 placementMatrix(const AssetPreset &p) {
    QMatrix4x4 m;
    m.translate(p.position + QVector3D(.5, .5, .5));
    m.rotate(-p.rotation.y(), 0, 1, 0);
    m.scale(p.scale.x() < 0 ? -1 : 1, 1, p.scale.z() < 0 ? -1 : 1);
    m.translate(-.5, -.5, -.5);
    m.scale(std::abs(p.scale.x()), p.scale.y(), std::abs(p.scale.z()));
    return m;
}

namespace {
QJsonArray vec3(const QVector3D &v) {
    return {v.x(), v.y(), v.z()};
}
bool readVec3(const QJsonValue &value, QVector3D &out) {
    const auto a = value.toArray();
    if (a.size() != 3)
        return false;
    for (const auto &v : a)
        if (!v.isDouble() || !std::isfinite(v.toDouble()) || std::abs(v.toDouble()) > 1e9)
            return false;
    out = {float(a[0].toDouble()), float(a[1].toDouble()), float(a[2].toDouble())};
    return true;
}
bool readInteger(const QJsonValue &value, int &out, int low, int high) {
    const double n = value.toDouble();
    if (!value.isDouble() || !std::isfinite(n) || n != std::floor(n) || n < low || n > high)
        return false;
    out = int(n);
    return true;
}
bool id(const QString &s) {
    return !s.isEmpty() && s.size() <= 96 && !s.contains(QRegularExpression("[^A-Za-z0-9_.-]"));
}
double hash01(double x, double z, uint32_t seed) {
    uint64_t n = uint64_t(std::llround(x * 4096)) * 0x9e3779b185ebca87ull ^
                 uint64_t(std::llround(z * 4096)) * 0xc2b2ae3d27d4eb4full ^ seed;
    n ^= n >> 30;
    n *= 0xbf58476d1ce4e5b9ull;
    n ^= n >> 27;
    n *= 0x94d049bb133111ebull;
    n ^= n >> 31;
    return double(n & 0x1fffffull) / double(0x200000);
}
QJsonObject base(const QString &idValue, const QString &name) {
    return {{"id", idValue}, {"name", name}};
}
bool text(const QJsonObject &o, const char *key, QString &out, bool required = true) {
    if (!o.contains(key))
        return !required;
    if (!o[key].isString() || o[key].toString().size() > 4096)
        return false;
    out = o[key].toString();
    return true;
}
} // namespace

bool PcgGraph::validate(QString &error) const {
    PcgPlan plan;
    return compileGraph(*this, plan, error);
}
double PcgGraph::evaluate(double x, double z, double height, double slope, uint32_t seed,
                          QString *error) const {
    PcgPlan p;
    QString e;
    if (!compileGraph(*this, p, e)) {
        if (error)
            *error = e;
        return 0;
    }
    return p.evaluate({x, z, height, height, slope, 0, 0, 1, seed});
}

QJsonObject PcgGraph::toJson() const {
    QJsonArray ns, cs;
    for (const auto &n : nodes)
        ns.append(QJsonObject{{"id", n.id}, {"type", n.type}, {"parameters", n.parameters}});
    for (const auto &c : connections)
        cs.append(QJsonObject{
            {"fromNode", c.fromNode}, {"fromPort", c.fromPort}, {"toNode", c.toNode}, {"toPort", c.toPort}});
    return {{"id", id},           {"name", name}, {"version", version}, {"surfaceMaterial", surfaceMaterial},
            {"enabled", enabled}, {"nodes", ns},  {"connections", cs}};
}
bool PcgGraph::fromJson(const QJsonObject &o, PcgGraph &out, QString &error) {
    if (!text(o, "id", out.id) || !text(o, "name", out.name, false) || !o["nodes"].isArray() ||
        !o["connections"].isArray()) {
        error = "PCG 图数据无效";
        return false;
    }
    out.version = o["version"].toInt(1);
    out.enabled = o["enabled"].toBool(true);
    out.surfaceMaterial = o["surfaceMaterial"].toBool();
    out.nodes.clear();
    out.connections.clear();
    for (const auto &v : o["nodes"].toArray()) {
        const auto n = v.toObject();
        PcgNode node{n["id"].toString(), n["type"].toString(), n["parameters"].toObject()};
        out.nodes.push_back(node);
    }
    for (const auto &v : o["connections"].toArray()) {
        const auto c = v.toObject();
        out.connections.push_back({c["fromNode"].toString(), c["fromPort"].toString(), c["toNode"].toString(),
                                   c["toPort"].toString()});
    }
    if (out.version == 1) {
        const auto has = [&](QStringView type) {
            return std::any_of(out.nodes.begin(), out.nodes.end(),
                               [&](const auto &n) { return n.type == type; });
        };
        bool material = has(u"output_surface"), scatter = has(u"output_scatter");
        if (material != scatter)
            out.surfaceMaterial = material;
    }
    return out.validate(error);
}

QMatrix4x4 PcgVolume::orientation() const {
    QMatrix4x4 m;
    if (!rotation.isNull()) {
        const auto center = (min + max) * .5f;
        m.translate(center);
        m.rotate(rotation.y(), 0, 1, 0);
        m.rotate(rotation.x(), 1, 0, 0);
        m.rotate(rotation.z(), 0, 0, 1);
        m.translate(-center);
    }
    return m;
}
QRectF PcgVolume::footprint() const {
    const auto pose = orientation();
    auto lo = pose.map(min), hi = lo;
    for (int i = 0; i < 8; ++i) {
        auto p = pose.map(
            QVector3D(i & 1 ? max.x() : min.x(), i & 2 ? max.y() : min.y(), i & 4 ? max.z() : min.z()));
        lo.setX(std::min(lo.x(), p.x()));
        lo.setZ(std::min(lo.z(), p.z()));
        hi.setX(std::max(hi.x(), p.x()));
        hi.setZ(std::max(hi.z(), p.z()));
    }
    return {lo.x(), lo.z(), hi.x() - lo.x(), hi.z() - lo.z()};
}
QJsonObject PcgVolume::toJson() const {
    return {{"id", id},
            {"name", name},
            {"graphId", graphId},
            {"min", vec3(min)},
            {"max", vec3(max)},
            {"rotation", vec3(rotation)},
            {"seedDomain", seedDomain},
            {"transition", transition},
            {"seed", double(seed)},
            {"enabled", enabled},
            {"visible", visible},
            {"sourceId", sourceId},
            {"contributionOnly", contributionOnly},
            {"overrides", overrides}};
}
bool PcgVolume::fromJson(const QJsonObject &o, PcgVolume &out, QString &error) {
    if (!text(o, "id", out.id) || !text(o, "name", out.name, false) ||
        !text(o, "graphId", out.graphId, false) || !readVec3(o["min"], out.min) ||
        !readVec3(o["max"], out.max) ||
        !readVec3(o.contains("rotation") ? o.value("rotation") : QJsonValue(QJsonArray{0, 0, 0}),
                  out.rotation) ||
        !o["transition"].isDouble()) {
        error = "PCG 范围数据无效";
        return false;
    }
    out.transition = std::clamp(float(o["transition"].toDouble()), 0.f, 4096.f);
    double seed = o["seed"].toDouble(1);
    if (!std::isfinite(seed) || seed < 0 || seed > 4294967295. || std::floor(seed) != seed) {
        error = "种子必须为0…4294967295的整数";
        return false;
    }
    out.seed = uint32_t(seed);
    out.seedDomain = o["seedDomain"].toString();
    out.overrides = o["overrides"].toObject();
    out.enabled = o["enabled"].toBool(true);
    out.visible = o["visible"].toBool(true);
    out.sourceId = o["sourceId"].toString();
    out.contributionOnly = o["contributionOnly"].toBool(true);
    return true;
}

QJsonObject StructureAsset::toJson(bool includeBlocks) const {
    QJsonArray b, m, entitiesJson, partsJson;
    for (const auto &part : parts) partsJson.append(part.toJson(includeBlocks));
    for (auto &e : entities)
        entitiesJson.append(
            QJsonObject{{"position", vec3(e.position)}, {"nbt", QString::fromLatin1(e.nbt.toBase64())}});
    for (auto &v : markers)
        m.append(v);
    if (includeBlocks)
        for (auto &v : blocks)
            b.append(QJsonObject{{"x", v.x},
                                 {"y", v.y},
                                 {"z", v.z},
                                 {"state", v.state},
                                 {"nbt", QString::fromLatin1(v.nbt.toBase64())}});
    return {{"id", id},
            {"name", name},
            {"sourcePath", sourcePath},
            {"format", format},
            {"width", width},
            {"height", height},
            {"depth", depth},
            {"pivot", vec3(pivot)},
            {"groundBlend", groundBlend},
            {"category", category},
            {"placement", placement},
            {"markers", m},
            {"blocks", b},
            {"entities", entitiesJson},
            {"parts", partsJson},
            {"modelOrigin", vec3(modelOrigin)},
            {"diagnostic", diagnostic},
            {"defaultRotation", vec3(defaultRotation)},
            {"defaultScale", vec3(defaultScale)}};
}
bool StructureAsset::fromJson(const QJsonObject &o, StructureAsset &out, QString &error) {
    if (!text(o, "id", out.id) || !text(o, "name", out.name, false) ||
        !text(o, "sourcePath", out.sourcePath, false) || !text(o, "format", out.format, false) ||
        !readVec3(o["pivot"], out.pivot)) {
        error = "结构资产数据无效";
        return false;
    }
    out.groundBlend = 0;
    if (!readInteger(o["width"], out.width, 0, 4096) ||
        !readInteger(o["height"], out.height, 0, 4096) ||
        !readInteger(o["depth"], out.depth, 0, 4096) ||
        (o.contains("groundBlend") && !readInteger(o["groundBlend"], out.groundBlend, 0, 2)) ||
        !o["blocks"].isArray()) {
        error = "结构尺寸、地基参数或方块列表无效";
        return false;
    }
    out.placement = o["placement"].toString("place");
    out.markers.clear();
    for (const auto &v : o["markers"].toArray())
        out.markers << v.toString();
    out.blocks.clear();
    for (const auto &v : o["blocks"].toArray()) {
        auto b = v.toObject();
        StructureBlock block;
        if (!v.isObject() || !readInteger(b["x"], block.x, 0, out.width - 1) ||
            !readInteger(b["y"], block.y, 0, out.height - 1) ||
            !readInteger(b["z"], block.z, 0, out.depth - 1) || !b["state"].isString()) {
            error = "方块坐标必须是结构范围内的整数，方块状态必须是文本";
            return false;
        }
        block.state = b["state"].toString();
        block.nbt = QByteArray::fromBase64(b["nbt"].toString().toLatin1());
        out.blocks.push_back(std::move(block));
    }
    out.entities.clear();
    for (auto e : o["entities"].toArray()) {
        StructureEntity entity;
        if (!readVec3(e.toObject()["position"], entity.position)) {
            error = "实体坐标无效";
            return false;
        }
        entity.nbt = QByteArray::fromBase64(e.toObject()["nbt"].toString().toLatin1());
        out.entities.push_back(entity);
    }
    out.category = o["category"].toString();
    if (out.category.isEmpty() && std::any_of(out.blocks.begin(), out.blocks.end(), [](const auto &b) {
            return b.state.section('[', 0, 0).endsWith("_leaves");
        }))
        out.category = "plant";
    if (out.category == "plant" || out.category == "building" || out.category == "cave" ||
        out.category.isEmpty())
        out.category = out.isOpen() ? "open" : "closed";
    out.parts.clear();out.modelOrigin={};
    if (o.contains("modelOrigin") && !readVec3(o["modelOrigin"], out.modelOrigin)) { error="建筑原点无效"; return false; }
    if (o.contains("parts") && (!o["parts"].isArray() || o["parts"].toArray().size()>4096)) {error="部件列表无效";return false;}
    for (auto v : o["parts"].toArray()) { StructurePart part; if (!StructurePart::fromJson(v.toObject(), part, error)) return false; out.parts.push_back(std::move(part)); }
    if (!validModel(out,error)) return false;
    out.diagnostic = o["diagnostic"].toString();
    if (o.contains("defaultRotation") && !readVec3(o["defaultRotation"], out.defaultRotation)) {
        error = "资产默认旋转无效";
        return false;
    }
    if (o.contains("defaultScale") && !readVec3(o["defaultScale"], out.defaultScale)) {
        error = "资产默认缩放无效";
        return false;
    }
    return out.width >= 0 && out.width <= 4096 && out.height >= 0 && out.height <= 4096 && out.depth >= 0 &&
           out.depth <= 4096;
}
QJsonObject AssetPreset::toJson() const {
    return {{"id", id},
            {"name", name},
            {"assetId", assetId},
            {"filePath", filePath},
            {"position", vec3(position)},
            {"rotation", vec3(rotation)},
            {"scale", vec3(scale)},
            {"enabled", enabled}};
}
bool AssetPreset::fromJson(const QJsonObject &o, AssetPreset &out, QString &error) {
    if (!text(o, "id", out.id) || !text(o, "name", out.name, false) || !text(o, "assetId", out.assetId) ||
        !readVec3(o["position"], out.position) || !readVec3(o["rotation"], out.rotation) ||
        !readVec3(o["scale"], out.scale)) {
        error = "资产预设数据无效";
        return false;
    }
    out.filePath = o["filePath"].toString();
    out.enabled = o["enabled"].toBool(true);
    return true;
}
int RiverProfile::depthAt(int band) const {
    if (band>=0 && band<int(depths.size())) return depths[band];
    const double d=(2.*band+(width%2?0:1))/width;
    return std::max(1,qRound(depth*(1.-d*d*d)));
}
QJsonObject RiverProfile::toJson() const {
    QJsonArray shape;
    for (int d:depths) shape.append(d);
    QJsonObject cells;
    for (auto it=paint.cbegin();it!=paint.cend();++it) cells[QString::number(it.key())]=it.value();
    return {{"id",id},{"name",name},{"width",width},{"depth",depth},{"bank",bank},
            {"sideWidth",sideWidth},{"bedLayers",bedLayers},{"bed",bed},{"side",side},
            {"shore",shore},{"depths",shape},{"paint",cells}};
}
bool RiverProfile::fromJson(const QJsonObject &o,RiverProfile &r,QString &error) {
    if (!text(o,"id",r.id) || !text(o,"name",r.name) ||
        !readInteger(o["width"],r.width,2,256) || !readInteger(o["depth"],r.depth,1,64) ||
        !readInteger(o["bank"],r.bank,0,24) || !readInteger(o["sideWidth"],r.sideWidth,0,32) ||
        !readInteger(o["bedLayers"],r.bedLayers,1,16) || !o["bed"].isString() ||
        !o["side"].isString() || !o["shore"].isString() ||
        !o["depths"].isArray() || !o["paint"].isObject()) {
        error="河道截面尺寸或材质无效";return false;
    }
    r.bed=o["bed"].toString();r.side=o["side"].toString();r.shore=o["shore"].toString();
    const auto shape=o["depths"].toArray();
    const int bands=(r.width+1)/2;
    if (!shape.isEmpty() && shape.size()!=bands) {error="截面列数与河宽不符";return false;}
    r.depths.clear();r.paint.clear();
    for (const auto d:shape) {
        int h;
        if (!readInteger(d,h,1,r.depth)) {error="截面深度越界";return false;}
        r.depths.push_back(h);
    }
    const auto cells=o["paint"].toObject();
    for (auto it=cells.begin();it!=cells.end();++it) {
        bool ok=false;
        const int k=it.key().toInt(&ok);
        if (!ok || QString::number(k)!=it.key() || k<0 || k/16>=bands ||
            k%16>=r.bedLayers || !it.value().isString() || it.value().toString().isEmpty()) {
            error="截面方块位置或材质无效";return false;
        }
        r.paint[k]=it.value().toString();
    }
    return true;
}
QJsonObject WaterNode::style() const {
    auto o=toJson();
    for (auto k:{"id","name","position","enabled","basin","excludeSea","individual","alternate","fluid","automatic","locked"}) o.remove(k);
    return o;
}
bool WaterNode::applyStyle(const QJsonObject &patch,QString &error) {
    const auto fields=style();
    auto o=toJson();
    for (auto it=patch.begin();it!=patch.end();++it)
        if (fields.contains(it.key())) o[it.key()]=it.value();
    WaterNode next;
    if (!fromJson(o,next,error)) return false;
    *this=std::move(next);
    return true;
}
QJsonObject WaterNode::fluid() const {
    return {{"kind",lava?"lava":"water"},{"viscosity",viscosity},{"speed",speed},{"cooling",cooling},
            {"crust",crust},{"accretion",accretion},{"glow",glow},{"contact",contact}};
}
bool WaterNode::setFluid(QJsonObject changes,QString &error) {
    auto data=fluid();
    for(auto i=changes.constBegin();i!=changes.constEnd();++i) {
        if(!data.contains(i.key())){error="未知流体设置";return false;}
        data[i.key()]=i.value();
    }
    if((data["kind"]!="water"&&data["kind"]!="lava")||
       !readInteger(data["viscosity"],viscosity,0,100)||!readInteger(data["speed"],speed,1,400)||
       !readInteger(data["cooling"],cooling,0,32768)||!readInteger(data["crust"],crust,0,100)||
       !readInteger(data["accretion"],accretion,0,16)||!readInteger(data["glow"],glow,0,100)||
       !readInteger(data["contact"],contact,0,2)) {error="流体参数超出范围";return false;}
    lava=data["kind"]=="lava";
    return true;
}
QJsonObject WaterNode::toJson() const {
    QJsonObject data{{"id",id},{"name",name},{"position",vec3(position)},{"enabled",enabled},
                     {"bed",bed},{"bank",bank},{"basin",basin},{"shore",shore},
                     {"bedGraph",bedGraph},{"shoreGraph",shoreGraph}};
    if (!excludeSea && (lava||fluid()!=WaterNode{}.fluid())) data["fluid"]=fluid();
    if (automatic)data["automatic"]=true;
    if (locked)data["locked"]=true;
    if (excludeSea) data["excludeSea"]=true;
    if (individual) data["individual"]=true;
    if (!alternate.isEmpty()) data["alternate"]=alternate;
    if (!basin) {
        data["profileId"]=profileId;
        data["useProfile"]=useProfile;
        data["width"]=width;
        data["depth"]=depth;
        data["side"]=side;
        data["sideWidth"]=sideWidth;
        data["bedLayers"]=bedLayers;
    }
    return data;
}
bool WaterNode::fromJson(const QJsonObject &o, WaterNode &n, QString &error) {
    if (!text(o,"id",n.id) || !text(o,"name",n.name) || !readVec3(o["position"],n.position) ||
        (o.contains("width") && !readInteger(o["width"],n.width,2,256)) ||
        (o.contains("bank") && !readInteger(o["bank"],n.bank,0,24)) ||
        (o.contains("bed") && !o["bed"].isString()) ||
        (o.contains("basin") && !o["basin"].isBool()) ||
        (o.contains("excludeSea") && !o["excludeSea"].isBool()) ||
        (o.contains("profileId") && !o["profileId"].isString()) ||
        (o.contains("individual") && !o["individual"].isBool()) ||
        (o.contains("alternate") && !o["alternate"].isObject()) ||
        (o.contains("useProfile") && !o["useProfile"].isBool()) ||
        (o.contains("side") && !o["side"].isString()) ||
        (o.contains("sideWidth") && !readInteger(o["sideWidth"],n.sideWidth,0,32)) ||
        (o.contains("bedLayers") && !readInteger(o["bedLayers"],n.bedLayers,1,16)) ||
        (o.contains("shore") && !o["shore"].isString()) ||
        (o.contains("bedGraph") && !o["bedGraph"].isString()) ||
        (o.contains("shoreGraph") && !o["shoreGraph"].isString()) ||
        (o.contains("depth") && !readInteger(o["depth"],n.depth,1,64)) ||
        (o.contains("enabled") && !o["enabled"].isBool()) ||
        (o.contains("followGround") && !o["followGround"].isBool())) {
        error="水源需要有效位置、2–256 格宽度和 1–64 格水深";
        return false;
    }
    n.bed=o["bed"].toString("minecraft:gravel");
    // Early lake placements had no discriminator, just the generated name.
    n.excludeSea=o["excludeSea"].toBool();
    if((o.contains("fluid") && (!o["fluid"].isObject() || n.excludeSea)) ||
       (o.contains("automatic")&&!o["automatic"].isBool()) || (o.contains("locked")&&!o["locked"].isBool())) {
        error="无效的水源类型或锁定状态";return false;
    }
    n.automatic=o["automatic"].toBool();n.locked=o["locked"].toBool();
    if(!n.setFluid(o["fluid"].toObject(),error))return false;
    n.basin=o.contains("basin") ? o["basin"].toBool() : n.name.startsWith("湖泊 · ");
    if (n.basin) { n.width=9; n.depth=3; }
    n.shore=o["shore"].toString();
    n.bedGraph=o["bedGraph"].toString();
    n.shoreGraph=o["shoreGraph"].toString();
    n.individual=o["individual"].toBool();
    n.alternate=o["alternate"].toObject();
    if (!n.basin) {
        n.side=o["side"].toString();
        n.profileId=o["profileId"].toString();
        n.useProfile=o["useProfile"].toBool();
    }
    n.enabled=o["enabled"].toBool(true);
    return true;
}
QJsonObject WaterEdge::toJson() const {
    QJsonObject o{{"id",id},{"from",from},{"to",to},{"mode",mode},{"meander",meander},{"fallAt",fallAt},{"enabled",enabled}};
    if(maxCut!=32)o["maxCut"]=maxCut;
    if(automatic)o["automatic"]=true;
    if(locked)o["locked"]=true;
    return o;
}
bool WaterEdge::fromJson(const QJsonObject &o, WaterEdge &e, QString &error) {
    if (!text(o,"id",e.id) || !text(o,"from",e.from) || !text(o,"to",e.to) ||
        (o.contains("mode") && !o["mode"].isString()) ||
        (o.contains("maxCut") && !readInteger(o["maxCut"],e.maxCut,0,384)) ||
        (o.contains("automatic")&&!o["automatic"].isBool()) || (o.contains("locked")&&!o["locked"].isBool()) ||
        (o.contains("meander") && !readInteger(o["meander"],e.meander,0,100)) ||
        (o.contains("fallAt") && !readInteger(o["fallAt"],e.fallAt,5,95)) ||
        (o.contains("enabled") && !o["enabled"].isBool())) {
        error="水道连接或参数无效";return false;
    }
    e.automatic=o["automatic"].toBool();e.locked=o["locked"].toBool();
    e.mode=o["mode"].toString("auto");
    e.enabled=o["enabled"].toBool(true);
    return true;
}
bool RoadStyle::validateSamples(QString &error) const {
    if (width < 1 || width > 64 || length < 1 || length > 64 || samples.size() > size_t(width * length)) {
        error = "道路采样图案的宽度与重复长度须在 1 到 64 格内";
        return false;
    }
    QSet<int> occupied;
    for (const auto &s : samples) {
        if (s.x < 0 || s.x >= width || s.z < 0 || s.z >= length || s.chance < 0 || s.chance > 100 ||
            occupied.contains(s.x + width * s.z)) {
            error = "道路采样点坐标越界、重复或铺设概率不在 0 到 100 之间";
            return false;
        }
        occupied.insert(s.x + width * s.z);
        BlockState state;
        if (!s.block.isEmpty() && !parseCreationBlock(s.block, state, error)) return false;
    }
    return true;
}
QJsonObject RoadStyle::toJson() const {
    QJsonArray points;
    for (const auto &s : samples)
        points.append(QJsonObject{{"x",s.x},{"z",s.z},{"block",s.block},{"chance",s.chance}});
    return {{"id",id},{"name",name},{"width",width},{"surface",surface},{"bend",bend},{"bendSeed",bendSeed},
            {"length", length}, {"samples", points}};
}
bool RoadStyle::fromJson(const QJsonObject &o, RoadStyle &out, QString &error) {
    if (!text(o, "id", out.id) || !text(o, "name", out.name) ||
        !text(o, "surface", out.surface) || o["width"].toInt()<1 || o["width"].toInt()>64) {
        error = "道路资产需要名称、路面方块和 1 到 64 格的宽度";
        return false;
    }
    out.width = o["width"].toInt();
    out.bend = std::clamp(o["bend"].toInt(),0,128);
    out.bendSeed = std::clamp(o["bendSeed"].toInt(42),0,999999);
    out.length = 1;
    out.samples.clear();
    if ((o.contains("length") && !readInteger(o["length"], out.length, 1, 64)) ||
        (o.contains("samples") && (!o["samples"].isArray() || o["samples"].toArray().size() > out.width * out.length))) {
        error = "道路采样图案长度或数量无效";
        return false;
    }
    for (const auto &v : o["samples"].toArray()) {
        const auto p = v.toObject();
        RoadSample s;
        if (!readInteger(p["x"], s.x, 0, out.width - 1) || !readInteger(p["z"], s.z, 0, out.length - 1) ||
            !text(p,"block",s.block) || (p.contains("chance") && !readInteger(p["chance"], s.chance, 0, 100))) {
            error = "道路采样点坐标、方块或概率无效";
            return false;
        }
        out.samples.push_back(std::move(s));
    }
    return out.validateSamples(error);
}
QJsonObject RoadNode::toJson() const {
    return {{"id", id}, {"name", name}, {"position", vec3(position)}, {"enabled", enabled}, {"styleId",styleId},
            {"lift",lift},{"curve",curve},{"autoRoute",autoRoute}};
}
bool RoadNode::fromJson(const QJsonObject &o, RoadNode &out, QString &error) {
    out.lift = out.curve = 0;
    out.autoRoute = o["autoRoute"].toBool();
    if (!text(o, "id", out.id) || !text(o, "name", out.name, false) ||
        (o.contains("lift") && !readInteger(o["lift"],out.lift,0,64)) ||
        (o.contains("curve") && !readInteger(o["curve"],out.curve,0,100)) ||
        (o.contains("autoRoute") && !o["autoRoute"].isBool()) ||
        !readVec3(o["position"], out.position)) {
        error = "道路节点数据无效";
        return false;
    }
    out.enabled = o["enabled"].toBool(true);
    out.styleId = o["styleId"].toString();
    return true;
}
QJsonObject RoadEdge::toJson() const {
    QJsonObject result{{"id", id},
            {"from", from},
            {"to", to},
            {"styleId",styleId},
            {"followTerrain",followTerrain},{"bend",bend},{"bendSeed",bendSeed},
            {"width", width},
            {"surface", surface},
            {"bridge", bridge},
            {"tunnel", tunnel},
            {"enabled", enabled},
            {"maxSlope", maxSlope},
            {"clearance", clearance}, {"autoRoute", autoRoute}, {"maxCut", maxCut},
            {"bendOverride", bendOverride}};
    if (!guide.empty()) {
        QJsonArray points;
        for (auto p : guide) points.append(vec3(p));
        result["guide"] = points;
    }
    if (sampleOffset != 0) result["sampleOffset"] = sampleOffset;
    return result;
}
bool RoadEdge::fromJson(const QJsonObject &o, RoadEdge &out, QString &error) {
    if (!text(o, "id", out.id) || !text(o, "from", out.from) || !text(o, "to", out.to) ||
        !text(o, "surface", out.surface, false)) {
        error = "道路连接数据无效";
        return false;
    }
    out.width = std::clamp(o["width"].toInt(5), 1, 64);
    out.styleId = o["styleId"].toString();
    out.followTerrain = o["followTerrain"].toBool(false);
    out.bend = std::clamp(o["bend"].toInt(),0,128);
    out.bendSeed = std::clamp(o["bendSeed"].toInt(42),0,999999);
    out.bridge = o["bridge"].toBool(false);
    out.tunnel = o["tunnel"].toBool(false);
    out.maxSlope = float(o["maxSlope"].toDouble(30));
    out.clearance = o["clearance"].toInt(5);
    out.enabled = o["enabled"].toBool(true);
    out.autoRoute = o["autoRoute"].toBool();
    out.bendOverride = o["bendOverride"].toBool();
    out.sampleOffset = o["sampleOffset"].toDouble();
    out.maxCut = 8;
    if ((o.contains("maxCut") && !readInteger(o["maxCut"], out.maxCut, 0, 64)) ||
        (o.contains("sampleOffset") && !o["sampleOffset"].isDouble()) ||
        (o.contains("autoRoute") && !o["autoRoute"].isBool()) ||
        (o.contains("bendOverride") && !o["bendOverride"].isBool()) ||
        (o.contains("guide") && (!o["guide"].isArray() || o["guide"].toArray().size() > 65537))) {
        error = "道路选线参数或控制线无效";
        return false;
    }
    out.guide.clear();
    for (const auto &point : o["guide"].toArray()) {
        QVector3D p;
        if (!readVec3(point, p)) {
            error = "道路控制点坐标无效";
            return false;
        }
        out.guide.push_back(p);
    }
    return validateRoadGuide(out, error);
}
QJsonObject CaveMarker::toJson() const {
    return {{"id", id},         {"assetId", assetId}, {"kind", kind}, {"position", vec3(position)},
            {"end", vec3(end)}, {"enabled", enabled}, {"name",name}, {"rotation",vec3(rotation)}};
}
bool CaveMarker::fromJson(const QJsonObject &o, CaveMarker &out, QString &error) {
    out.name=o["name"].toString();
    if(o.contains("rotation")&&!readVec3(o["rotation"],out.rotation)){error="开口旋转无效";return false;}
    if (!text(o, "id", out.id) || !text(o, "assetId", out.assetId) || !text(o, "kind", out.kind) ||
        !readVec3(o["position"], out.position)) {
        error = "洞穴标记数据无效";
        return false;
    }
    if (o.contains("end")) {
        if (!readVec3(o["end"], out.end)) {
            error = "洞穴标记终点必须是有效三维数值坐标";
            return false;
        }
    } else
        out.end = out.position;
    out.enabled = o["enabled"].toBool(true);
    return true;
}

QJsonObject saveCreation(const CreationState &s) {
    QJsonArray g, v, a, p, n, e, c, styles;
    QJsonArray profiles;
    for (const auto &profile:s.riverProfiles) profiles.append(profile.toJson());
    for (const auto &style : s.roadStyles) styles.append(style.toJson());
    for (auto &x : s.graphs)
        g.append(x.toJson());
    for (auto &x : s.volumes)
        v.append(x.toJson());
    for (auto &x : s.assets)
        a.append(x.toJson());
    for (auto &x : s.presets)
        p.append(x.toJson());
    for (auto &x : s.roadNodes)
        n.append(x.toJson());
    for (auto &x : s.roadEdges)
        e.append(x.toJson());
    QJsonArray waterNodes,waterEdges;
    for (const auto &x:s.waterNodes) waterNodes.append(x.toJson());
    for (const auto &x:s.waterEdges) waterEdges.append(x.toJson());
    QJsonArray beds;
    for (auto it=s.bedEdits.cbegin(); it!=s.bedEdits.cend(); ++it) {
        QJsonArray row{it.key().first,it.key().second,it->owner,it->height,it->material};
        if (it->reference!=-9999) row.append(it->reference);
        beds.append(row);
    }
    for (auto &x : s.caveMarkers)
        c.append(x.toJson());
    QJsonArray library;
    for (const auto &asset : s.pcgAssets)
        library.append(asset.toJson());
    QJsonObject foldersByAsset;
    for (auto it = s.assetFolders.cbegin(); it != s.assetFolders.cend(); ++it)
        foldersByAsset[it.key()] = it.value();
    return {{"folders", QJsonArray::fromStringList(s.folders)},
            {"assetFolders", foldersByAsset},
            {"pcgAssets", library},
            {"version", 1},
            {"graphs", g},
            {"volumes", v},
            {"assets", a},
            {"presets", p},
            {"riverProfiles",profiles},{"roadStyles", styles},
            {"roadNodes", n},
            {"roadEdges", e},
            {"waterNodes",waterNodes},{"waterEdges",waterEdges},{"bedEdits",beds},
            {"caveMarkers", c}};
}
bool loadCreation(const QJsonObject &o, CreationState &s, QString &error) {
    if (o.isEmpty()) {
        s = {};
        return true;
    }
    auto arr = [&](const char *k) { return o[k].isArray() && o[k].toArray().size() <= 4096; };
    for (auto k : {"graphs", "volumes", "assets", "presets", "roadNodes", "roadEdges", "caveMarkers"})
        if (!arr(k)) {
            error = "创作数据数组无效";
            return false;
        }
    s = {};
    for (auto f : o["folders"].toArray())
        s.folders.append(f.toString());
    const auto locations = o["assetFolders"].toObject();
    for (auto it = locations.begin(); it != locations.end(); ++it)
        s.assetFolders.insert(it.key(), it.value().toString());
    for (const auto &v : o["graphs"].toArray()) {
        PcgGraph x;
        if (!PcgGraph::fromJson(v.toObject(), x, error))
            return false;
        s.graphs.push_back(std::move(x));
    }
    for (const auto &v : o["volumes"].toArray()) {
        PcgVolume x;
        if (!PcgVolume::fromJson(v.toObject(), x, error))
            return false;
        s.volumes.push_back(std::move(x));
    }
    for (const auto &v : o["assets"].toArray()) {
        StructureAsset x;
        if (!StructureAsset::fromJson(v.toObject(), x, error))
            return false;
        s.assets.push_back(std::move(x));
    }
    for (const auto &v : o["presets"].toArray()) {
        AssetPreset x;
        if (!AssetPreset::fromJson(v.toObject(), x, error))
            return false;
        s.presets.push_back(std::move(x));
    }
    if (o.contains("riverProfiles") && !arr("riverProfiles")) {error="河道截面列表无效";return false;}
    for (const auto &v:o["riverProfiles"].toArray()) {
        RiverProfile x;
        if (!RiverProfile::fromJson(v.toObject(),x,error)) return false;
        s.riverProfiles.push_back(std::move(x));
    }
    if (o.contains("roadStyles") && !arr("roadStyles")) {error="道路资产列表无效";return false;}
    size_t roadSamples = 0;
    for (const auto &v : o["roadStyles"].toArray()) {
        RoadStyle x;
        if (!RoadStyle::fromJson(v.toObject(),x,error)) return false;
        if ((roadSamples += x.samples.size()) > 262144) {
            error = "道路图案采样点总量超过 262144";
            return false;
        }
        s.roadStyles.push_back(std::move(x));
    }
    for (const auto &v : o["roadNodes"].toArray()) {
        RoadNode x;
        if (!RoadNode::fromJson(v.toObject(), x, error))
            return false;
        s.roadNodes.push_back(std::move(x));
    }
    size_t roadPoints = 0;
    for (const auto &v : o["roadEdges"].toArray()) {
        RoadEdge x;
        if (!RoadEdge::fromJson(v.toObject(), x, error))
            return false;
        if ((roadPoints += x.guide.size()) > 262144) {
            error = "拆分道路控制点总量过大，请减少路段";
            return false;
        }
        s.roadEdges.push_back(std::move(x));
    }
    if (o.contains("bedEdits")) {
        const auto beds=o.value("bedEdits").toArray();
        if (!o.value("bedEdits").isArray() || beds.size()>1000000) {
            error="河床编辑数据无效或超过 100 万列";
            return false;
        }
        for (const auto &item:beds) {
            const auto row=item.toArray();
            const int x=row.at(0).toInt(INT_MAX), z=row.at(1).toInt(INT_MAX);
            const int h=row.at(3).toInt(INT_MAX);
            const int reference=row.size()==6?row.at(5).toInt(INT_MAX):-9999;
            if ((row.size()!=5 && row.size()!=6) || (row.size()==6 && (reference < -63 || reference>319)) ||
                x < -10000000 || x>10000000 || z < -10000000 || z>10000000 ||
                h < -63 || h>319 || row.at(2).toString().isEmpty() || !row.at(4).isString() ||
                s.bedEdits.contains({x,z})) {
                error="河床编辑坐标或材质无效";
                return false;
            }
            s.bedEdits.insert({x,z},BedEdit{row.at(2).toString(),h,row.at(4).toString(),reference});
        }
    }
    for (auto key:{"waterNodes","waterEdges"})
        if (o.contains(key) && !arr(key)) {error="水系数据列表无效";return false;}
    for (const auto &v:o["waterNodes"].toArray()) {
        WaterNode n;
        if (!WaterNode::fromJson(v.toObject(),n,error)) return false;
        s.waterNodes.push_back(std::move(n));
    }
    for (const auto &v:o["waterEdges"].toArray()) {
        WaterEdge e;
        if (!WaterEdge::fromJson(v.toObject(),e,error)) return false;
        s.waterEdges.push_back(std::move(e));
    }
    for (const auto &v : o["caveMarkers"].toArray()) {
        CaveMarker x;
        if (!CaveMarker::fromJson(v.toObject(), x, error))
            return false;
        s.caveMarkers.push_back(std::move(x));
    }
    if (o.contains("pcgAssets")) {
        if (!arr("pcgAssets")) {
            error = "PCG资产库无效";
            return false;
        }
        QSet<QString> ids;
        for (const auto &value : o["pcgAssets"].toArray()) {
            PcgAsset asset;
            if (!PcgAsset::fromJson(value.toObject(), asset, error))
                return false;
            if (value.toObject()["version"].toInt() == 1 &&
                !indexGraph(s, value.toObject(), asset.volume.graphId, error))
                return false;
            if (ids.contains(asset.id)) {
                error = "PCG资产ID重复";
                return false;
            }
            ids.insert(asset.id);
            s.pcgAssets.push_back(std::move(asset));
        }
    }
    return validateCreation(s, error);
}

QJsonObject PcgAsset::toJson() const {
    return {{"type", "pcg-volume"}, {"version", 2}, {"id", id}, {"name", name}, {"volume", volume.toJson()}};
}
bool PcgAsset::fromJson(const QJsonObject &o, PcgAsset &out, QString &error) {
    const int version = o["version"].toInt();
    if (o["type"] != "pcg-volume" || (version != 1 && version != 2) || !text(o, "id", out.id) ||
        !text(o, "name", out.name, false) ||
        !PcgVolume::fromJson(o["volume"].toObject(), out.volume, error) || !out.volume.sourceId.isEmpty()) {
        error = "PCG范围资产无效";
        return false;
    }
    return true;
}
bool importStructureJson(const QString &path, StructureAsset &asset, QString &error) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        error = f.errorString();
        return false;
    }
    QJsonParseError p;
    auto d = QJsonDocument::fromJson(f.readAll(), &p);
    if (p.error != QJsonParseError::NoError || !d.isObject()) {
        error = "结构 JSON 无效；Sponge/WorldEdit NBT 导入将在资产解析器中继续扩展";
        return false;
    }
    if (!StructureAsset::fromJson(d.object(), asset, error))
        return false;
    asset.sourcePath = QFileInfo(path).absoluteFilePath();
    asset.format = "worldbench-structure-json";
    return true;
}

CaveAnalysis analyzeCave(const std::vector<uint8_t> &solid, int width, int height, int depth,
                         const std::vector<QVector3D> &portals, const std::vector<QVector3D> &interiorSeeds) {
    StructureAsset asset;
    asset.id = "analysis";
    asset.width = width;
    asset.height = height;
    asset.depth = depth;
    if (width < 1 || height < 1 || depth < 1 || solid.size() != size_t(width) * height * depth)
        return {};
    for (int y = 0; y < height; ++y)
        for (int z = 0; z < depth; ++z)
            for (int x = 0; x < width; ++x)
                if (solid[(y * depth + z) * width + x])
                    asset.blocks.push_back({x, y, z, "minecraft:stone"});
    std::vector<CaveMarker> markers;
    for (auto p : portals) {
        CaveMarker m;
        m.assetId = asset.id;
        m.kind = "portal";
        m.position = m.end = p;
        markers.push_back(m);
    }
    for (auto p : interiorSeeds) {
        CaveMarker m;
        m.assetId = asset.id;
        m.kind = "interior";
        m.position = m.end = p;
        markers.push_back(m);
    }
    return analyzeAssetCave(asset, markers);
}

std::vector<QVector3D> buildRoadPolyline(const std::vector<RoadNode> &nodes, const RoadEdge &edge,
                                         float spacing) {
    auto a = std::find_if(nodes.begin(), nodes.end(), [&](const auto &n) { return n.id == edge.from; });
    auto b = std::find_if(nodes.begin(), nodes.end(), [&](const auto &n) { return n.id == edge.to; });
    if (a == nodes.end() || b == nodes.end())
        return {};
    return buildRoadPolyline(*a, *b, edge, spacing);
}

std::vector<QVector3D> buildRoadPolyline(const RoadNode &start, const RoadNode &end, const RoadEdge &edge,
                                         float spacing) {
    auto a = &start, b = &end;
    if (edge.guide.size() >= 2) {
        auto line = edge.guide;
        // Keep authored samples exact until a node moves. Endpoint drags
        // displace the rest of the guide without rerolling the bend seed.
        const auto shiftA = a->position - line.front(), shiftB = b->position - line.back();
        for (size_t i = 0; i < line.size(); ++i) {
            float t = float(i) / float(line.size() - 1);
            line[i] += shiftA * (1 - t) + shiftB * t;
        }
        line.front() = a->position;
        line.back() = b->position;
        return line;
    }
    // Sample in a canonical direction so reconnecting the same two nodes
    // from the other end gives the same path, including at grid boundaries.
    const bool reverse = a->id>b->id;
    if (reverse) std::swap(a,b);
    const QVector3D delta = b->position - a->position;
    const float length = delta.length();
    const int count = std::max(2, int(std::ceil(length / std::max(.25f, spacing))) + 1);
    std::vector<QVector3D> out;
    out.reserve(count);
    for (int i = 0; i < count; ++i)
        out.push_back(a->position + delta * (float(i) / (count - 1)));
    const float horizontal=std::hypot(delta.x(),delta.z());
    if ((edge.bend>0 || a->curve || b->curve) && horizontal>=4) {
        const QVector3D normal(-delta.z()/horizontal,0,delta.x()/horizontal);
        // Fade to zero offset and zero lateral velocity at junctions. Cap
        // displacement on short spans and keep bends broader than the road.
        const float cap = std::min(128.f,horizontal*.15f);
        const float startAmplitude = std::min(float(edge.bend) + cap*a->curve*.01f,cap);
        const float endAmplitude = std::min(float(edge.bend) + cap*b->curve*.01f,cap);
        const float amplitude = std::max(startAmplitude,endAmplitude);
        const float span=std::max({16.f,amplitude*4.f,edge.width*2.f});
        const int spans=std::max(2,int(std::round(horizontal/span)));
        uint32_t hash=uint32_t(edge.bendSeed);
        for(const auto &id:{a->id,b->id})
            for(const auto ch:id) hash=(hash^ch.unicode())*16777619u;
        auto random=[&] {
            hash+=0x9e3779b9u;
            auto h=hash;
            h=(h^(h>>16))*0x7feb352du;
            h=(h^(h>>15))*0x846ca68bu;
            return float((h^(h>>16))>>8)/16777216.f;
        };
        std::vector<float> offsets(spans+1);
        float side=random()<.5f?-1.f:1.f;
        for(int k=1;k<spans;++k) {
            offsets[k]=side*(.38f+.62f*random());
            if(random()<.8f)side=-side;
        }
        for(int i=1;i<count-1;++i) {
            const float u=float(i)*spans/(count-1);
            const int k=std::min(spans-1,int(u));
            const float t=u-k;
            const float strength = std::lerp(startAmplitude,endAmplitude,float(i)/(count-1));
            out[i]+=normal*(strength*std::lerp(offsets[k],offsets[k+1],t*t*(3-2*t)));
        }
    }
    if(reverse)std::reverse(out.begin(),out.end());
    return out;
}
} // namespace wb
