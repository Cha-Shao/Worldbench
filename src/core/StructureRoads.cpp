#include "World.h"
#include <QSet>
#include <cmath>
#include <limits>
#include <queue>
#include <stdexcept>

namespace wb {
namespace {
bool validSettings(const RoadSettings &s) {
    if (!std::isfinite(s.density) || s.density < .001 || s.density > 1. ||
        !std::isfinite(s.bend) || s.bend < 0. || s.bend > 100. ||
        (s.blend != "normal" && s.blend != "intersect" && s.blend != "difference") ||
        s.widthOverflow < 0 || s.widthOverflow > 32 || s.assets.size() > 64)
        return false;
    return std::all_of(s.assets.begin(), s.assets.end(), [](const auto &a) {
        return a.assetId.size() <= 256 && std::isfinite(a.weight) && a.weight >= 0. && a.weight <= 1000000.;
    });
}
bool validNode(const RoadNode &n) {
    auto p = n.position;
    return !n.id.isEmpty() && n.network.size() <= 256 && n.name.size() <= 256 &&
        std::isfinite(p.lengthSquared()) && std::abs(p.x()) <= 10000000 &&
        std::abs(p.z()) <= 10000000 && p.y() >= World::MinY && p.y() < World::MaxY &&
        validSettings(n.settings) && validSettings(n.common);
}
} // namespace

QJsonObject RoadSettings::toJson() const {
    QJsonArray rows;
    for (const auto &a : assets) rows.append(QJsonObject{{"assetId", a.assetId}, {"weight", a.weight}});
    return {{"density", density}, {"bend", bend}, {"seed", seed}, {"blend", blend}, {"widthOverflow", widthOverflow}, {"assets", rows}};
}
bool RoadSettings::fromJson(const QJsonObject &o, RoadSettings &out, QString &error) {
    auto fail = [&] { error = "请检查道路密度、弯曲度、种子、混合方式和结构权重"; return false; };
    RoadSettings s;
    if (o.contains("density")) s.density = o["density"].toDouble(-1.);
    if (o.contains("bend")) s.bend = o["bend"].toDouble(-1.);
    if (o.contains("seed")) {
        s.seed = o["seed"].toInt();
        if (!o["seed"].isDouble() || o["seed"].toDouble() != s.seed) return fail();
    }
    // Pre.66 saved an explicit blend, with no shoulder outside the footprint.
    if (o.contains("widthOverflow")) s.widthOverflow = o["widthOverflow"].toInt(-1);
    else if (o.contains("blend")) s.widthOverflow = 0;
    if (o.contains("blend")) s.blend = o["blend"].toString();
    if (o.contains("assets") && (!o["assets"].isArray() || o["assets"].toArray().size() > 64))
        return fail();
    for (const auto &v : o["assets"].toArray()) {
        const auto row = v.toObject();
        if (!row["assetId"].isString()) return fail();
        s.assets.push_back({row["assetId"].toString(), row.contains("weight") ? row["weight"].toDouble(-1.) : 1.});
    }
    if (!validSettings(s)) return fail();
    out = std::move(s);
    return true;
}
QJsonObject RoadNode::toJson() const {
    return {{"id", id}, {"name", name}, {"network", network}, {"enabled", enabled},
            {"position", QJsonArray{position.x(), position.y(), position.z()}},
            {"followTerrain", followTerrain}, {"individual", individual},
            {"settings", settings.toJson()}, {"common", common.toJson()}};
}
bool RoadNode::fromJson(const QJsonObject &o, RoadNode &out, QString &error) {
    auto fail = [&] { error = "道路节点位置或参数无效"; return false; };
    RoadNode n;
    n.id = o["id"].toString();
    n.name = o["name"].toString("道路节点");
    n.network = o["network"].toString();
    const auto p = o["position"].toArray();
    if (p.size() != 3 || !p.at(0).isDouble() || !p.at(1).isDouble() || !p.at(2).isDouble() ||
        (o.contains("network") && !o["network"].isString()) || (o.contains("name") && !o["name"].isString()))
        return fail();
    n.position = QVector3D(p.at(0).toDouble(), p.at(1).toDouble(), p.at(2).toDouble());
    for (auto key : {"enabled", "followTerrain", "individual"})
        if (o.contains(key) && !o[key].isBool()) return fail();
    n.enabled = o["enabled"].toBool(true);
    n.followTerrain = o["followTerrain"].toBool(true);
    n.individual = o["individual"].toBool(false);
    if (o.contains("settings") && (!o["settings"].isObject() ||
        !RoadSettings::fromJson(o["settings"].toObject(), n.settings, error))) return fail();
    if (o.contains("common") && (!o["common"].isObject() ||
        !RoadSettings::fromJson(o["common"].toObject(), n.common, error))) return fail();
    if (!validNode(n)) return fail();
    out = std::move(n);
    return true;
}
QJsonObject RoadEdge::toJson() const {
    return {{"id", id}, {"from", from}, {"to", to}, {"enabled", enabled}};
}
bool RoadEdge::fromJson(const QJsonObject &o, RoadEdge &out, QString &error) {
    RoadEdge e{o["id"].toString(), o["from"].toString(), o["to"].toString(), o["enabled"].toBool(true)};
    if (e.id.isEmpty() || e.from.isEmpty() || e.to.isEmpty() || e.from == e.to ||
        (o.contains("enabled") && !o["enabled"].isBool())) {
        error = "道路连接无效";
        return false;
    }
    out = std::move(e);
    return true;
}

bool validateRoads(const CreationState &s, QString &error) {
    if (s.roadNodes.empty() && s.roadEdges.empty()) return true;
    auto fail = [&](const QString &why) { error = why; return false; };
    if (s.roadNodes.size() > 4096 || s.roadEdges.size() > 4096) return fail("单个场景最多支持 4096 个道路节点及连接");
    QSet<QString> assets, nodes;
    for (const auto &a : s.assets) assets.insert(a.id);
    for (const auto &n : s.roadNodes) {
        if (!validNode(n) || nodes.contains(n.id)) return fail("道路节点或参数无效");
        nodes.insert(n.id);
        for (auto style : {&n.settings, &n.common})
            for (const auto &choice : style->assets)
                if (!choice.assetId.isEmpty() && !assets.contains(choice.assetId))
                    return fail("道路引用的结构资产不存在：" + choice.assetId);
    }
    QSet<QPair<QString, QString>> edges;
    for (const auto &e : s.roadEdges) {
        const auto pair = qMakePair(std::min(e.from, e.to), std::max(e.from, e.to));
        if (!nodes.contains(e.from) || !nodes.contains(e.to) || e.from == e.to || edges.contains(pair))
            return fail("道路连接重复、端点相同或节点不存在");
        edges.insert(pair);
    }
    return true;
}

int roadLevel(const World &w, const RoadNode &n) {
    const int x = qRound(n.position.x()), z = qRound(n.position.z());
    const int y = n.followTerrain && w.contains(x, 0, z) ? int(w.heights[w.column(x, z)]) : qRound(n.position.y());
    return std::clamp(y, World::MinY + 1, World::MaxY - 2);
}

namespace {
QPoint columnOf(const RoadNode &n) { return {qRound(n.position.x()), qRound(n.position.z())}; }
int span(QPoint a, QPoint b) { return std::max(std::abs(a.x()-b.x()), std::abs(a.y()-b.y())); }
QRect searchArea(QPoint a, QPoint b) {
    const int pad = std::clamp(32 + span(a, b) / 2, 32, 512);
    return QRect(a, b).normalized().adjusted(-pad, -pad, pad, pad).united(QRect(a, QSize(1, 1))).united(QRect(b, QSize(1, 1)));
}
// Match the discretised pivot, scale, mirrors and quarter turns in place().
// A pivot may be outside the structure, so width alone is not a safe halo.
int stampRadius(const StructureAsset &a) {
    auto extent=[](int length, float pivot, float scale) {
        const int k=std::clamp(qRound(std::abs(scale)),1,8);
        const int start=-int(pivot)*k;
        return std::max(std::abs(start),std::abs(start+length*k-1));
    };
    return std::max(extent(a.width,a.pivot.x(),a.defaultScale.x()),
                    extent(a.depth,a.pivot.z(),a.defaultScale.z()));
}
struct RoadIndex {
    QHash<QString,const RoadNode *> nodes;
    QHash<QString,const RoadEdge *> edges;
    QHash<QString,const StructureAsset *> assets;
    explicit RoadIndex(const CreationState &s) {
        for (const auto &n:s.roadNodes) nodes.insert(n.id,&n);
        for (const auto &e:s.roadEdges) edges.insert(e.id,&e);
        for (const auto &a:s.assets) assets.insert(a.id,&a);
    }
    QRect footprint(const RoadEdge &edge) const {
        const auto *a=nodes.value(edge.from), *b=nodes.value(edge.to);
        if (!edge.enabled || !a || !b || !a->enabled || !b->enabled) return {};
        int radius=0;
        for (const auto *n:{a,b})
            for (const auto &choice:n->style().assets)
                if (const auto *asset=assets.value(choice.assetId))
                    radius=std::max(radius,stampRadius(*asset));
        // Width is interpolated independently from the selected structure.
        const int halo=radius+std::max(a->style().widthOverflow,b->style().widthOverflow)+1;
        return searchArea(columnOf(*a),columnOf(*b)).adjusted(-halo,-halo,halo,halo);
    }
};
uint32_t mixBits(uint32_t n) {
    n ^= n >> 16;
    n *= 0x7feb352du;
    n ^= n >> 15;
    n *= 0x846ca68bu;
    return n ^ (n >> 16);
}
double unit(uint32_t n) { return double(mixBits(n)) / 4294967296.; }
uint32_t hashPoint(QPoint p) { return mixBits(uint32_t(p.x()) * 0x9e3779b9u + uint32_t(p.y())); }
struct RoadBudget {
    size_t steps = 0, vertices = 0, placements = 0, expanded = 0;
    const std::function<void()> &checkpoint;
    void tick() {
        if ((++steps & 1023u) == 0) checkpoint();
        if (steps > 6000000) throw std::runtime_error("道路采样超出预算，请缩小路网或分区编辑");
    }
};
struct Path {
    const World &w;
    const RoadNode &a, &b;
    QPoint start, end;
    int h0, h1, d0, d1;
    QRect area;
    RoadBudget &budget;
    bool gradedFill=false;
    int ground(QPoint p) const { return w.heights[w.column(p.x(), p.y())]; }
    int level(QPoint p) const {
        // Interpolate the user offsets rather than raw heights. Both
        // endpoints raised by five therefore lift the whole segment by
        // five while retaining the terrain underneath.
        int h = ground(p);
        if (!d0 && !d1) return h;
        const auto dir = end-start;
        const auto q = p-start;
        if (gradedFill) {
            // The dominant coordinate advances by at most one block per
            // step. Interpolate the two explicit elevations and never cut a
            // ridge to make room for the fill.
            const double t=std::abs(dir.x())>=std::abs(dir.y())
                ? double(q.x())/dir.x() : double(q.y())/dir.y();
            return std::max(h,qRound(std::lerp(double(h0),double(h1),std::clamp(t,0.,1.))));
        }
        const double t = std::clamp(double(QPoint::dotProduct(q,dir)) /
                                    std::max(1,QPoint::dotProduct(dir,dir)),0.,1.);
        h += qRound(std::lerp(double(d0),double(d1),t));
        auto shape = [&](QPoint center, int top, int delta) {
            if (delta > 0) h = std::max(h, top - span(center, p));
            if (delta < 0) h = std::min(h, top + span(center, p));
        };
        shape(start, h0, d0);
        shape(end, h1, d1);
        return std::clamp(h, World::MinY + 1, World::MaxY - 2);
    }
    double noise(double t, uint32_t seed) const {
        double result = 0;
        double weight = 1.;
        for (int i = 0; i < 5; ++i) {
            const double x = t * (2 << i);
            const int k = int(x);
            const double f = x-k;
            const double smooth = f*f*(3.-2.*f);
            const uint32_t j = seed + i*1024u + k;
            result += weight * (std::lerp(unit(j), unit(j+1), smooth)*2.-1.);
            weight *= .39;
        }
        return result;
    }
    // An offset field continuous across octave boundaries. Never move the
    // actual junctions, even for a different per-node bend or random seed.
    double offset(double t) const {
        const auto &u = a.style(), &v = b.style();
        if (u.bend == 0. && v.bend == 0.) return 0.;
        const uint32_t salt = hashPoint(start) ^ hashPoint(end);
        const double amount = std::lerp(u.bend * noise(t, salt ^ uint32_t(u.seed)),
                                       v.bend * noise(t, salt ^ uint32_t(v.seed)), t);
        return 4.*t*(1.-t) * std::min(160., .22 * span(start, end)) * amount * .01;
    }
    std::vector<QPoint> guide() {
        const int n = span(start, end);
        const double dx = end.x()-start.x(), dz = end.y()-start.y();
        const double length = std::hypot(dx, dz);
        std::vector<QPoint> path{start};
        if (!n) return {};
        for (int i = 1; i <= n; ++i) {
            budget.tick();
            const double t = double(i)/n, shift = offset(t)/length;
            QPoint p(std::clamp(qRound(start.x()+dx*t-dz*shift), area.left(), area.right()),
                     std::clamp(qRound(start.y()+dz*t+dx*shift), area.top(), area.bottom()));
            const auto q = path.back();
            const int count = span(q, p);
            for (int j=1; j<=count; ++j)
                path.push_back(q + (p-q)*(double(j)/count));
        }
        return path;
    }
    bool traversable(QPoint p, QPoint q, int h, int k) const {
        if (std::abs(h-k) > 1 || !w.hasPartition(q.x(),q.y())) return false;
        if (p.x() != q.x() && p.y() != q.y()) {
            // Do not cross a cliff through a diagonal crack.
            auto wall = [&](QPoint r) {
                if (!w.hasPartition(r.x(),r.y())) return true;
                int v = level(r);
                return std::abs(v-h)>1 || std::abs(v-k)>1;
            };
            if (wall({p.x(),q.y()}) && wall({q.x(),p.y()})) return false;
        }
        return true;
    }
    bool safeGrade(const std::vector<QPoint> &line) const {
        if (line.empty() || level(start)!=h0 || level(end)!=h1) return false;
        int previous=h0;
        for (size_t i=1;i<line.size();++i) {
            const int h=level(line[i]);
            if (!traversable(line[i-1],line[i],previous,h)) return false;
            previous=h;
        }
        return true;
    }
    std::vector<QPoint> raisedFallback() {
        // Two raised, fixed nodes can span a steep valley that has no route
        // when interpolating offsets from the underlying terrain. Only use
        // a supported grade after the terrain-following search has failed.
        if (a.followTerrain || b.followTerrain || d0<=0 || d1<=0 ||
            start==end || std::abs(h1-h0)>span(start,end)) return {};
        gradedFill=true;
        auto line=guide();
        if (!safeGrade(line)) return {};
        return line;
    }
    std::vector<QPoint> route() {
        const auto preferred = guide();
        if (preferred.empty() || level(start)!=h0 || level(end)!=h1) return {};
        if (safeGrade(preferred)) return preferred;
        // Bounded sparse A*: no world-sized fields even for 16K projects.
        struct Visit { double cost; int parent; bool done; };
        struct Entry {
            double priority;
            int index;
            bool operator<(const Entry &b) const {
                if (priority != b.priority) return priority > b.priority;
                return index > b.index;
            }
        };
        std::priority_queue<Entry> pending;
        std::unordered_map<int,Visit> seen;
        auto id = [&](QPoint p){return w.column(p.x(),p.y());};
        auto point = [&](int i){return QPoint(w.originX+i%w.width,w.originZ+i/w.width);};
        pending.push({0.,id(start)});
        seen.emplace(id(start), Visit{0.,-1,false});
        const double dx=end.x()-start.x(), dz=end.y()-start.y(), len=std::hypot(dx,dz);
        while (!pending.empty() && seen.size() < 131072) {
            budget.tick();
            int i=pending.top().index;
            pending.pop();
            auto &v=seen.at(i);
            if (v.done) continue;
            v.done=true;
            auto p=point(i);
            if (p==end) {
                std::vector<QPoint> line;
                for (int k=i; k>=0; k=seen.at(k).parent) line.push_back(point(k));
                std::reverse(line.begin(),line.end());
                return line;
            }
            const auto cost=v.cost;
            const int h=level(p);
            for (int z=-1; z<=1; ++z)
                for (int x=-1; x<=1; ++x) {
                    if (!x && !z) continue;
                    auto q=p+QPoint(x,z);
                    if (!area.contains(q) || !w.hasPartition(q.x(),q.y())) continue;
                    const int index=id(q);
                    auto prior=seen.find(index);
                    if (prior!=seen.end() && prior->second.done) continue;
                    const int k=level(q);
                    if (!traversable(p,q,h,k)) continue;
                    const double u=q.x()-start.x(), r=q.y()-start.y();
                    const double t=std::clamp((u*dx+r*dz)/(len*len),0.,1.);
                    const double distance=std::abs((r*dx-u*dz)/len-offset(t));
                    const double g=cost+(x && z ? 1.41421356237 : 1.)+.6*std::abs(k-h)+.035*distance;
                    if (prior!=seen.end() && prior->second.cost <= g) continue;
                    seen.insert_or_assign(index, Visit{g,i,false});
                    pending.push({g+1.08*std::hypot(q.x()-end.x(),q.y()-end.y()),index});
                }
        }
        return {};
    }
};
} // namespace

bool roadAffected(const World &w, const QRect &area) {
    if (w.creation.roadEdges.empty()) return false;
    const RoadIndex index(w.creation);
    for (const auto &edge : w.creation.roadEdges)
        if (index.footprint(edge).intersects(area)) return true;
    return false;
}

QRect roadEditArea(const CreationState &before, const CreationState &after) {
    if ((before.roadNodes.empty() && after.roadNodes.empty()) ||
        before.volumes!=after.volumes || before.graphs!=after.graphs || before.presets!=after.presets ||
        before.waterNodes!=after.waterNodes || before.waterEdges!=after.waterEdges ||
        before.riverProfiles!=after.riverProfiles || before.bedEdits!=after.bedEdits)
        return {};
    const RoadIndex from(before), to(after);
    QSet<QString> changedAssets;
    for (const auto &a:before.assets) {
        const auto *other=to.assets.value(a.id);
        if (!other || a!=*other) changedAssets.insert(a.id);
    }
    for (const auto &a:after.assets)
        if (!from.assets.contains(a.id)) changedAssets.insert(a.id);
    if (before.caveMarkers!=after.caveMarkers)
        for (const auto *s:{&before,&after})
            for (const auto &marker:s->caveMarkers) changedAssets.insert(marker.assetId);
    // A changed template can alter every winner and collision in a PCG field.
    if (!changedAssets.isEmpty())
        for (const auto &graph:after.graphs)
            for (const auto &id:scatterReferences(graph))
                if (changedAssets.contains(id)) return {};

    // Reordering surviving edges can change junction and overlapping stamp ownership.
    auto order=[](const CreationState &s,const RoadIndex &other) {
        QStringList ids;
        for (const auto &edge:s.roadEdges)
            if (other.edges.contains(edge.id)) ids.push_back(edge.id);
        return ids;
    };
    const bool reordered=order(before,to)!=order(after,from);
    QRect affected, isolated;
    auto include=[&](const CreationState &s,const RoadIndex &here,const RoadIndex &other) {
        QSet<QString> changed;
        for (const auto &n:s.roadNodes) {
            const auto *previous=other.nodes.value(n.id);
            if (!previous || n!=*previous ||
                std::any_of(n.style().assets.begin(),n.style().assets.end(),
                            [&](const auto &choice){return changedAssets.contains(choice.assetId);})) {
                changed.insert(n.id);
                isolated |= QRect(columnOf(n),QSize(1,1));
            }
        }
        for (const auto &e:s.roadEdges) {
            const auto *previous=other.edges.value(e.id);
            if (reordered || !previous || e!=*previous || changed.contains(e.from) || changed.contains(e.to))
                affected |= here.footprint(e);
        }
    };
    include(before,from,to);
    include(after,to,from);
    return affected.isEmpty()?isolated:affected;
}

QRect reroutedRoadArea(const CreationState &s,const RiverLines &before,const RiverLines &after) {
    if (s.roadEdges.empty() || before==after) return {};
    const RoadIndex index(s);
    QRect area;
    for (const auto &edge:s.roadEdges) {
        const auto a=before.constFind(edge.id),b=after.constFind(edge.id);
        if ((a==before.cend())!=(b==after.cend()) ||
            (a!=before.cend() && b!=after.cend() && *a!=*b))
            area |= index.footprint(edge);
    }
    return area;
}

void generateStructureRoads(const World &w, GeneratedCreation &out, const RoadPlacement &place,
                            const std::function<void()> &checkpoint) {
    if (w.creation.roadEdges.empty()) return;
    QHash<QString, const RoadNode *> nodes;
    for (const auto &n : w.creation.roadNodes) if (n.enabled) nodes.insert(n.id, &n);
    QHash<QString, const StructureAsset *> assets;
    for (const auto &a : w.creation.assets) assets.insert(a.id, &a);
    RoadBudget budget{0,0,0,0,checkpoint};
    const QRect bounds(w.originX,w.originZ,w.width,w.depth);
    QSet<QString> junctions;
    for (const auto &e : w.creation.roadEdges) {
        if (!e.enabled) continue;
        const auto *a = nodes.value(e.from), *b = nodes.value(e.to);
        if (!a || !b) continue;
        checkpoint();
        const auto start = columnOf(*a), end = columnOf(*b);
        const int h0 = roadLevel(w,*a), h1 = roadLevel(w,*b);
        const auto issue = [&](const QString &reason) {
            if (out.diagnostics.size() < 128)
                out.diagnostics << QString("道路 %1 → %2：%3").arg(a->name,b->name,reason);
        };
        if (!w.hasPartition(start.x(),start.y()) || !w.hasPartition(end.x(),end.y())) {
            issue("节点位于地形之外");
            continue;
        }
        Path path{w,*a,*b,start,end,h0,h1,h0-w.heights[w.column(start.x(),start.y())],
                  h1-w.heights[w.column(end.x(),end.y())],searchArea(start,end).intersected(bounds),budget};
        auto route = path.route();
        if (route.empty()) route=path.raisedFallback();
        if (route.empty() || std::any_of(route.begin(),route.end(),[&](QPoint p) {
                return !w.hasPartition(p.x(),p.y());
            })) {
            issue("未找到坡度不超过 45° 的路线，请调整节点高度或添加途经点");
            continue;
        }
        budget.vertices += route.size();
        if (budget.vertices > 1000000) throw std::runtime_error("道路总长度超过 100 万格，请分区编辑");
        auto &line = out.roadLines[e.id];
        auto &samples = out.roadSamples[e.id];
        line.reserve(route.size());
        std::vector<double> arc;
        arc.reserve(route.size());
        double distance = 0.;
        for (size_t i = 0; i < route.size(); ++i) {
            const auto p = route[i];
            line.emplace_back(float(p.x()), float(path.level(p)), float(p.y()));
            if (i) distance += (p-route[i-1]).manhattanLength()==2 ? 1.41421356237 : 1.;
            arc.push_back(distance);
        }
        const auto &u = a->style(), &v = b->style();
        double phase = 0.;
        for (size_t i = 0; i < route.size(); ++i) {
            budget.tick();
            // Integrate density along the arc, capping to one sample per
            // voxel. Include junctions even on short low-density segments.
            const double t = arc[i]/distance;
            if (i) {
                phase += (arc[i]-arc[i-1])*std::lerp(u.density,v.density,(arc[i]+arc[i-1])/(2.*distance));
                if (phase < 1.-1.e-9 && i+1 < route.size()) continue;
                phase -= std::floor(phase+1.e-9);
            }
            samples.push_back(line[i]);
            if (++budget.placements > 200000) throw std::runtime_error("道路采样超过 20 万个，请降低采样密度");
            const auto &n = t < .5 ? *a : *b;
            const auto &style = n.style();
            if (style.assets.empty()) continue;
            double total = 0.;
            for (auto &choice : style.assets) if (!choice.assetId.isEmpty()) total += choice.weight;
            if (total <= 0.) continue;
            if (i == 0 || i+1 == route.size()) {
                if (junctions.contains(n.id)) continue;
                junctions.insert(n.id);
            }
            double draw = unit(hashPoint(route[i]) ^ uint32_t(style.seed)) * total;
            const StructureAsset *asset = nullptr;
            for (const auto &choice : style.assets) {
                if (choice.assetId.isEmpty() || choice.weight <= 0.) continue;
                asset = assets.value(choice.assetId);
                if ((draw-=choice.weight) < 0.) break;
            }
            if (!asset) continue;
            // The authored +Z axis follows the road. Structure transforms
            // use quarter turns to keep block states and voxels coincident.
            const auto delta = route[std::min(i+2,route.size()-1)]-route[i>2?i-2:0];
            const int turn = std::abs(delta.x()) > std::abs(delta.y()) ?
                             (delta.x() > 0 ? 3 : 1) : (delta.y() < 0 ? 2 : 0);
            AssetPreset p;
            p.assetId = asset->id;
            p.id = "structure-road/" + e.id + "/" + QString::number(qulonglong(i));
            p.name = asset->name;
            p.rotation = asset->defaultRotation + QVector3D(0,turn*90,0);
            p.scale = asset->defaultScale;
            p.position = line[i];
            if (style.blend == "normal") p.position.setY(p.position.y()+1);
            const size_t scale = size_t(std::abs(p.scale.x()*p.scale.y()*p.scale.z()));
            size_t cost = asset->blocks.size()+asset->entities.size();
            if (asset->placement == "cave" && style.blend == "normal")
                cost += size_t(asset->width)*asset->height*asset->depth;
            budget.expanded += cost * scale;
            if (budget.expanded > 4000000)
                throw std::runtime_error("道路结构采样超过 400 万格计算预算，请降低密度或缩小结构");
            place(p, n.id, style.blend, qRound(std::lerp(double(u.widthOverflow),double(v.widthOverflow),t)));
        }
    }
}
} // namespace wb
