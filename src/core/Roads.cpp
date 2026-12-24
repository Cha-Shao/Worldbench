#include "World.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <stdexcept>
#include <tuple>

namespace wb {
namespace {
using Line = std::vector<QVector3D>;
double distanceXZ(QVector3D a, QVector3D b) {
    return std::hypot(double(b.x()) - a.x(), double(b.z()) - a.z());
}
QPoint cell(QVector3D p) {
    return {qRound(p.x()), qRound(p.z())};
}
bool paint(const RoadEdge &e) {
    return e.followTerrain && !e.bridge && !e.tunnel && !e.autoRoute;
}
double slopeLimit(const RoadEdge &e) {
    return std::tan(double(e.maxSlope) * 3.141592653589793 / 180.);
}
} // namespace

bool validateRoadGuide(const RoadEdge &e, QString &error) {
    if (!std::isfinite(e.sampleOffset) || e.sampleOffset < 0 || e.sampleOffset > 1.e9) {
        error = "道路图案起始距离无效";
        return false;
    }
    if ((e.autoRoute && (e.bridge || e.tunnel || e.followTerrain)) || e.maxCut < 0 || e.maxCut > 64) {
        error = "自动选线与其他道路模式不能同时启用，最大切填高度为 0 到 64 格";
        return false;
    }
    if (e.guide.empty()) return true;
    if (e.guide.size() < 2 || e.guide.size() > 65537) {
        error = "道路控制线采样数量无效";
        return false;
    }
    double length = 0;
    for (size_t i = 0; i < e.guide.size(); ++i) {
        auto p = e.guide[i];
        if (i) length += distanceXZ(e.guide[i-1], p);
        if (!std::isfinite(p.x()) || !std::isfinite(p.y()) || !std::isfinite(p.z()) ||
            std::abs(p.x()) > 1e9 || std::abs(p.z()) > 1e9 ||
            p.y() < World::MinY || p.y() >= World::MaxY || length > 65536) {
            error = "道路控制线坐标越界或过长";
            return false;
        }
    }
    return true;
}

bool splitRoad(CreationState &state, const World &world, const QString &edgeId,
               const QString &newNodeId, const QString &newEdgeId, float fraction, QString &error) {
    auto edge = std::find_if(state.roadEdges.begin(), state.roadEdges.end(),
                             [&](const auto &e) { return e.id == edgeId && e.enabled; });
    if (!std::isfinite(fraction) || fraction <= 0 || fraction >= 1 || !world.generated ||
        edge == state.roadEdges.end() || state.roadNodes.size() >= 4096 || state.roadEdges.size() >= 4096) {
        error = "请选择可用的路段内部，路网节点或路段最多 4096 个";
        return false;
    }
    const auto &lines = world.generated->roadLines;
    auto found = lines.constFind(edgeId);
    if (found == lines.cend() || found->size() < 3) {
        error = "路段尚未生成或过短，无法插入节点";
        return false;
    }
    const auto &line = *found;
    double length = 0;
    for (size_t i = 1; i < line.size(); ++i) length += distanceXZ(line[i-1], line[i]);
    size_t best = 0;
    double d = 0, nearest = std::numeric_limits<double>::max();
    for (size_t i = 1; i + 1 < line.size(); ++i) {
        d += distanceXZ(line[i-1], line[i]);
        if (cell(line[i]) == cell(line.front()) || cell(line[i]) == cell(line.back())) continue;
        const double delta = std::abs(d - length * fraction);
        if (delta < nearest) {
            nearest = delta;
            best = i;
        }
    }
    if (!best) {
        error = "路段过短，无法插入节点";
        return false;
    }
    // Existing curve samples belong to both new end caps. Retain even
    // sub-block offsets, since snapping a bend to a column reroutes its sides.
    RoadEdge head = *edge, tail = *edge;
    tail.id = newEdgeId;
    tail.from = head.to = newNodeId;
    head.guide.assign(line.begin(), line.begin() + best + 1);
    tail.guide.assign(line.begin() + best, line.end());
    for (size_t i = 1; i <= best; ++i)
        tail.sampleOffset += distanceXZ(line[i-1],line[i]);
    if (!validateRoadGuide(head, error) || !validateRoadGuide(tail, error)) return false;
    const auto label = QStringLiteral("道路节点 · %1").arg(state.roadNodes.size() + 1);
    RoadNode node{newNodeId, label, line[best], true, edge->styleId};
    bool raised = false;
    for (const auto &n : state.roadNodes) {
        if (n.id != edge->from && n.id != edge->to) continue;
        raised |= n.lift > 0;
        node.autoRoute |= n.autoRoute;
        const double weight = n.id == edge->from ? 1.-fraction : fraction;
        node.curve += int(std::round(weight*n.curve));
    }
    node.curve = std::min(node.curve,100);
    if (edge->followTerrain && raised) {
        const auto at = cell(node.position);
        if (world.contains(at.x(),0,at.y())) {
            const int h = world.heights[world.column(at.x(),at.y())];
            node.lift = std::clamp(qRound(node.position.y()) - h,0,64);
            node.position.setY(node.position.y()-node.lift);
        }
    }
    state.roadNodes.push_back(std::move(node));
    *edge = std::move(head);
    state.roadEdges.push_back(std::move(tail));
    return true;
}

QRect roadSearchArea(QVector3D a, QVector3D b, int width) {
    int margin = std::clamp(int(std::ceil(distanceXZ(a, b) * .45)), 20, 192) + width;
    return QRect(cell(a), cell(b)).normalized().adjusted(-margin, -margin, margin, margin);
}

namespace {
// A bounded search and a separate work counter for thick sections keep a
// malformed project from multiplying the world dimensions by the road count.
struct Work {
    const std::function<void()> &cancel;
    uint64_t probes = 0;
    size_t samples = 0;
    void tick() {
        if (!(++probes & 8191)) cancel();
        if (probes > 96000000) throw std::runtime_error("路网计算超出预算，请缩短道路或减小宽度");
    }
};
struct Surface {
    const World &w;
    const GeneratedCreation &out;
    int lift = 0;
    int ground(int x, int z) const {
        int key = w.column(x, z);
        auto it = out.heights.find(key);
        return it == out.heights.end() ? int(w.heights[key]) : it->second;
    }
    // The fast water-only top index deliberately excludes lava and crust.
    // Inspect the resolved post-deposition column for both kinds of fluid.
    int fluid(int x, int z, int h) const {
        if (out.channels) {
            auto it = out.channels->surface.find(w.column(x, z));
            if (it != out.channels->surface.end()) {
                const auto &c = it->second;
                if (c.curtain > c.bed) return c.curtain;
                if (c.fluidBlock) return World::MinY;
            }
        }
        if (h < w.seaLevel && !(out.excludedSea && out.excludedSea->contains(x, z)) &&
            (!w.imported || w.naturalBlock(x,h+1,z,h,&out) == Water)) return w.seaLevel;
        return World::MinY;
    }
};
struct Range {
    double lo = World::MinY + 1, hi = World::MaxY - 1;
    bool valid() const { return lo <= hi + 1.e-6; }
    void limit(double minimum, double maximum) {
        lo = std::max(lo, minimum);
        hi = std::min(hi, maximum);
    }
    void receive(const Range &r, double maxDelta) { limit(r.lo - maxDelta, r.hi + maxDelta); }
    double clamp(double v) const { return std::max(lo, std::min(hi, v)); }
};

// Evaluate actual shoulders as well as the centre of each corridor. Checking
// only the centreline would let a wide road eat the far bank of a narrow stream.
Range corridor(const Surface &surface, int x, int z, const RoadEdge &e, Work &work) {
    Range range;
    const int r = e.width / 2;
    for (int j = -r; j <= r; ++j)
        for (int i = -r; i <= r; ++i) {
            work.tick();
            if (i*i+j*j > (r+1)*(r+1)) continue;
            const int u = x + i, v = z + j;
            if (!surface.w.contains(u, 0, v)) return {1, 0};
            const int h = surface.ground(u, v);
            if (surface.fluid(u, v, h) > World::MinY) return {1, 0};
            range.limit(h - e.maxCut, h + e.maxCut + surface.lift);
            if (!range.valid()) return range;
        }
    return range;
}

// A* uses a canonical direction. Each label carries the vertical interval
// still reachable from the start; an impossible grade is not a cheap shortcut.
// Only a single label is retained per cell, so the search is intentionally
// conservative and may ask for a via point on complex switchbacks.
Line route(const Surface &surface, QVector3D a, QVector3D b, const RoadEdge &e, Work &work) {
    const auto &w = surface.w;
    const QRect area = roadSearchArea(a,b,e.width).intersected(QRect(w.originX,w.originZ,w.width,w.depth));
    const auto start = cell(a), goal = cell(b);
    if (!area.contains(start) || !area.contains(goal) || start == goal) return {};
    const double slope = slopeLimit(e);
    // Use exact world cells with a sparse frontier even on a long diagonal.
    constexpr int limit = 131072;
    struct Label {
        double cost = std::numeric_limits<double>::infinity();
        Range available, reachable;
        int parent = -1;
        bool closed = false;
        int h = 0;
    };
    using Item = std::pair<double, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> queue;
    std::unordered_map<int, Label> labels;
    const int first = w.column(start.x(), start.y()), last = w.column(goal.x(), goal.y());
    auto initialise = [&](int id, int x, int z) -> Label & {
        auto [it, fresh] = labels.try_emplace(id);
        auto &n = it->second;
        if (fresh) {
            n.h = surface.ground(x,z);
            n.available = corridor(surface,x,z,e,work);
            if (id == first) n.available.limit(a.y(), a.y());
            if (id == last) n.available.limit(b.y(), b.y());
        }
        return n;
    };
    auto &initial = initialise(first, start.x(), start.y());
    if (!initial.available.valid() || !initialise(last, goal.x(), goal.y()).available.valid()) return {};
    initial.reachable = initial.available;
    initial.cost = 0;
    queue.emplace(0., first);
    const auto pos = [&](int id) { return QPoint(w.originX + id % w.width, w.originZ + id / w.width); };
    while (!queue.empty() && labels.size() < limit) {
        const int id = queue.top().second;
        queue.pop();
        auto &here = labels.at(id);
        if (here.closed) continue;
        here.closed = true;
        if (id == last) {
            Line path;
            for (int p = last; p >= 0; p = labels.at(p).parent) {
                const auto at = pos(p);
                path.emplace_back(at.x(), labels.at(p).h, at.y());
            }
            std::reverse(path.begin(), path.end());
            path.front() = a;
            path.back() = b;
            return path;
        }
        const auto at = pos(id);
        for (int dz = -1; dz <= 1; ++dz)
            for (int dx = -1; dx <= 1; ++dx) {
                if (!dx && !dz) continue;
                work.tick();
                const int x = at.x() + dx, z = at.y() + dz;
                if (!area.contains(x,z)) continue;
                const int dest = w.column(x,z);
                auto &next = initialise(dest,x,z);
                if (next.closed || !next.available.valid()) continue;
                // Do not cut a diagonal across opposing riverbank corners.
                if (dx && dz && (!initialise(w.column(x, at.y()), x, at.y()).available.valid() ||
                                 !initialise(w.column(at.x(), z), at.x(), z).available.valid())) continue;
                const double step = dx && dz ? std::sqrt(2.) : 1.;
                Range reachable = next.available;
                reachable.receive(here.reachable, slope * step);
                if (!reachable.valid()) continue;
                const double cut = std::abs(next.h - reachable.clamp(next.h));
                double turn = 0;
                if (here.parent >= 0) {
                    const auto prev = at - pos(here.parent);
                    const double norm = std::hypot(double(prev.x()), double(prev.y())) * step;
                    turn = 1. - (dx * prev.x() + dz * prev.y()) / norm;
                }
                const double cost = here.cost + step + .45 * std::abs(next.h - here.h) +
                                    1.7 * cut + .2 * cut * cut + (1.5 + e.width * .25) * turn;
                if (cost >= next.cost) continue;
                next.cost = cost;
                next.reachable = reachable;
                next.parent = id;
                // Octile distance avoids expanding a wide fan of equal-cost
                // cells along a long diagonal on relatively smooth terrain.
                const int gx = std::abs(x-goal.x()), gz = std::abs(z-goal.y());
                const double remaining = std::max(gx,gz) + (std::sqrt(2.)-1.) * std::min(gx,gz);
                queue.emplace(cost + remaining * 1.08, dest);
            }
    }
    return {};
}


// Project a smooth profile into the feasible intervals in both directions.
// Averaging the two feasible profiles is still feasible, pins both junctions
// and avoids favouring whichever endpoint was dragged first.
bool profile(Line &line, const Surface &surface, const RoadEdge &e, Work &work,
             int liftA = 0, int liftB = 0) {
    const size_t n = line.size();
    if (n < 2) return false;
    const auto &w = surface.w;
    const bool painted = paint(e);
    std::vector<Range> limits(painted ? 0 : n);
    std::vector<double> step(painted ? 0 : n), forward(painted ? 0 : n);
    const double slope = slopeLimit(e);
    for (size_t i = 0; i < n; ++i) {
        work.tick();
        auto &p = line[i];
        const auto at = cell(p);
        int h = w.contains(at.x(),0,at.y()) ? surface.ground(at.x(),at.y()) : qRound(p.y());
        if (painted) {
            p.setY(float(h));
            continue;
        }
        if (e.autoRoute) limits[i] = corridor(surface,at.x(),at.y(),e,work);
        if (e.tunnel) limits[i].limit(World::MinY + 1, World::MaxY - 1 - e.clearance);
        if (i == 0 || i + 1 == n) limits[i].limit(p.y(), p.y());
        else if (!e.bridge && !e.tunnel && e.guide.empty()) {
            const double u = double(i) / (n-1);
            const double lifted = h + std::lerp(double(liftA),double(liftB),u*u*(3.-2.*u));
            p.setY(float(.65 * lifted + .35 * std::lerp(double(line.front().y()),double(line.back().y()),u)));
        }
        if (i) {
            step[i] = slope * distanceXZ(line[i-1],p);
            limits[i].receive(limits[i-1],step[i]);
        }
        if (!limits[i].valid()) return false;
    }
    if (painted) return true;
    for (size_t i = n - 1; i > 0; --i) {
        limits[i-1].receive(limits[i], step[i]);
        if (!limits[i-1].valid()) return false;
    }
    forward[0] = line[0].y();
    for (size_t i = 1; i < n; ++i) {
        auto r = limits[i];
        r.limit(forward[i-1]-step[i], forward[i-1]+step[i]);
        forward[i] = r.clamp(line[i].y());
    }
    double back = line.back().y();
    for (size_t i = n - 1; i > 0; --i) {
        auto r = limits[i-1];
        r.limit(back-step[i],back+step[i]);
        back = r.clamp(line[i-1].y());
        line[i-1].setY(float(.5 * (back + forward[i-1])));
    }
    return true;
}

struct Section {
    float squared;
    int y;
    int sample;
};
using Footprint = std::unordered_map<int,Section>;

// A cap is shared between adjacent sections. Choose the nearest sample, not
// the earliest stamp, or every ramp ends up short by half a road width.
Footprint raster(const World &w, const Line &line, const RoadEdge &e, Work &work,
                 const RoadStyle *pattern) {
    Footprint result;
    auto add = [&](int x, int z, int y, float dist, int sample) {
        if (!w.contains(x,0,z)) return;
        auto [it,fresh] = result.try_emplace(w.column(x,z), Section{dist,y,sample});
        auto &s = it->second;
        if (!fresh && (dist < s.squared || (dist == s.squared && y < s.y))) s = {dist,y,sample};
        if (result.size() > 1000000) throw std::runtime_error("道路影响超过100万地形列");
    };
    const float radius = e.width * .5f;
    const float shift = e.width % 2 ? 0.f : .5f;
    QPoint last;
    int previous = 0;
    bool initial = true;
    // Select the nearest sample first. Overlapping stamps must not paint
    // over an intentionally blank cell in a neighbouring row.
    auto stamp = [&](QVector3D p, QVector3D tangent, double distance) {
        work.tick();
        int y = qRound(p.y());
        const int row = pattern ? int(std::floor(distance + .5)) % pattern->length : 0;
        if (e.width == 1) {
            QPoint pt = cell(p);
            if (!initial && pt.x() != last.x() && pt.y() != last.y()) {
                // Always use the same shoulder at a diagonal step, even on
                // reversal or after a split at exactly this sample.
                const bool right = pt.x() > last.x();
                add(right ? pt.x() : last.x(), right ? last.y() : pt.y(), std::min(y,previous), 1.f,
                    pattern ? row*pattern->width + pattern->width/2 : 0);
            }
            const float dx = pt.x()-p.x(), dz = pt.y()-p.z();
            add(pt.x(),pt.y(),y,dx*dx+dz*dz,pattern ? row*pattern->width + pattern->width/2 : 0);
            last = pt;
            previous = y;
            initial = false;
            return;
        }
        const bool horizontal = std::abs(tangent.x()) >= std::abs(tangent.z());
        const float centerX = p.x() + (horizontal ? 0 : shift);
        const float centerZ = p.z() + (horizontal ? shift : 0);
        const float len = pattern ? std::max(.0001f,std::hypot(tangent.x(),tangent.z())) : 1.f;
        const int front = std::max(w.originZ, int(std::ceil(centerZ-radius)));
        const int back = std::min(w.originZ+w.depth-1, int(std::floor(centerZ+radius)));
        for (int z=front; z<=back; ++z) {
            const float dz = z-centerZ;
            const float reach = std::sqrt(std::max(0.f,radius*radius-dz*dz));
            const int left = std::max(w.originX,int(std::ceil(centerX-reach)));
            const int right = std::min(w.originX+w.width-1,int(std::floor(centerX+reach)));
            for (int x=left; x<=right; ++x) {
                work.tick();
                const float dx = x-centerX;
                int sample = 0;
                if (pattern) {
                    const float lateral = (dz*tangent.x()-dx*tangent.z()) / len;
                    const int col = std::clamp(int(std::floor((lateral/radius+1)*.5f*pattern->width)),
                                               0,pattern->width-1);
                    sample = row * pattern->width + col;
                }
                add(x,z,y,dx*dx+dz*dz,sample);
            }
        }
    };
    double distance = e.sampleOffset;
    stamp(line.front(),line[1]-line[0],distance);
    for (size_t i=1; i<line.size(); ++i) {
        const auto a = line[i-1], b = line[i];
        const double segment = distanceXZ(a,b);
        // Sparse A* vertices and stretched guides can be over a block apart.
        const int count = std::max(1,int(std::ceil(segment/.75)));
        for (int j=1; j<count; ++j)
            stamp(a+(b-a)*(float(j)/count),b-a,distance+segment*j/count);
        distance += segment;
        stamp(b,b-a,distance);
    }
    return result;
}

struct RoadCell {
    int y;
    Block block;
    int clearance;
    float distance;
    int rank;
    int lift;
};
// Two pieces of a split ramp overlap for half a road width. Merge caps
// with the same nearest-sample rule as raster(), without flattening the
// uphill side when the pieces happen to have different edge IDs.
bool owns(const RoadCell &candidate, const RoadCell &previous) {
    if (candidate.rank != previous.rank) return candidate.rank > previous.rank;
    if (candidate.distance != previous.distance) return candidate.distance < previous.distance;
    return candidate.y <= previous.y;
}
int priority(const RoadEdge &e) {
    return e.tunnel ? 3 : e.bridge ? 2 : paint(e) ? 0 : 1;
}

// Stable in world space across edits, file reorder, splits and local rebuilds.
bool passes(int x, int z, int seed, int chance) {
    if (chance >= 100) return true;
    if (!chance) return false;
    uint32_t n = uint32_t(x)*0x9e3779b9u ^ uint32_t(z)*0x7feb352du ^ uint32_t(seed);
    n ^= n >> 16;
    n *= 0x7feb352du;
    n ^= n >> 15;
    n *= 0x846ca68bu;
    return (n ^ (n >> 16)) % 100 < uint32_t(chance);
}

// Spread embankments out from the road edge, dropping one block per
// neighbour. Stop at dry natural ground, water, another road or the lift
// radius. No additional paving is placed on the shoulders.
void banks(const World &w, GeneratedCreation &out, const std::unordered_map<int,RoadCell> &ground,
           Work &work) {
    Surface surface{w,out};
    std::priority_queue<std::tuple<int,int,int>> queue;
    for (const auto &[key,s] : ground) {
        if (s.lift < 2) continue;
        const int h = surface.ground(w.originX+key%w.width,w.originZ+key/w.width);
        if (s.y > h+1) queue.emplace(s.y,key,std::min(s.y-h,s.lift));
    }
    while (!queue.empty()) {
        work.tick();
        const auto [y,key,remaining] = queue.top();
        queue.pop();
        const int x = w.originX + key%w.width, z = w.originZ + key/w.width;
        for (const auto step : {QPoint(1,0),QPoint(0,1),QPoint(-1,0),QPoint(0,-1)}) {
            const int u = x+step.x(), v = z+step.y();
            if (!w.contains(u,0,v)) continue;
            const int next = w.column(u,v);
            if (ground.contains(next)) continue;
            const int h = surface.ground(u,v);
            if (h >= y-1 || surface.fluid(u,v,h) > World::MinY ||
                (out.channels && out.channels->surface.contains(next))) continue;
            out.heights[next] = y-1;
            if (out.heights.size()>1000000) throw std::runtime_error("道路边坡影响超过100万地形列");
            if (remaining > 2) queue.emplace(y-1,next,remaining-1);
        }
    }
}
} // namespace

void generateRoads(const World &w, GeneratedCreation &out, QRect &dirty,
                   const std::function<uint32_t(const QString &)> &block,
                   const std::function<void(int,int,int,uint32_t,bool,bool)> &put,
                   const std::function<void()> &checkpoint) {
    Work work{checkpoint};
    Surface surface{w,out};
    // Compile sparse sample overrides once per active style.
    struct Tile { Block material; int chance; };
    QHash<QString,const RoadStyle *> patterns;
    QHash<QString,std::vector<Tile>> tiles;
    for (const auto &style : w.creation.roadStyles)
        if (!style.samples.empty()) patterns.insert(style.id,&style);
    QHash<QString,const RoadNode *> nodes;
    for (const auto &n : w.creation.roadNodes)
        if (n.enabled) nodes.insert(n.id, &n);
    std::vector<const RoadEdge *> edges;
    for (const auto &e : w.creation.roadEdges)
        if (e.enabled && nodes.contains(e.from) && nodes.contains(e.to)) edges.push_back(&e);
    // Shared cells have a stable owner even after a file reorder. Graded
    // junctions take precedence over paint, then wider routes, then the ID.
    std::sort(edges.begin(), edges.end(), [](auto a, auto b) {
        if (priority(*a) != priority(*b)) return priority(*a) < priority(*b);
        if (a->width != b->width) return a->width < b->width;
        return a->id > b->id;
    });
    std::unordered_map<int,RoadCell> ground;
    std::unordered_map<int,std::vector<RoadCell>> elevated;
    size_t spans = 0;
    const auto previous = w.generated.get();
    for (const auto *edge : edges) {
        const auto &a = *nodes.value(edge->from), &b = *nodes.value(edge->to);
        const bool autoNode = (a.autoRoute || b.autoRoute) && edge->followTerrain && !edge->bridge && !edge->tunnel;
        RoadEdge resolved;
        const int lift = edge->bridge || edge->tunnel ? 0 : std::max(a.lift,b.lift);
        if (autoNode || lift) {
            resolved = *edge;
            resolved.followTerrain = false;
            resolved.autoRoute |= autoNode;
        }
        const RoadEdge &e = autoNode || lift ? resolved : *edge;
        surface.lift = lift;
        const bool deck = e.bridge || e.tunnel;
        const bool painted = paint(e);
        const bool flip = std::tie(a.id) > std::tie(b.id);
        auto warn = [&](const QString &message) {
            if (out.diagnostics.size() < 64)
                out.diagnostics << QStringLiteral("道路 %1 → %2：%3").arg(a.name,b.name,message);
        };
        auto skip = [&] {
            warn(QStringLiteral("无法满足端点高度、坡度、切填或水体限制，已跳过此段。请添加途经点绕行或改用桥隧。"));
        };
        if (cell(a.position) == cell(b.position)) {
            skip();
            continue;
        }
        const auto raised = [&](RoadNode n) {
            if (deck || (!lift && !autoNode)) return n;
            const auto at = cell(n.position);
            // An inserted node can lie partway up a graded ramp, between
            // voxel heights. Preserve the exact guide Y until the node moves.
            const bool pinned = !e.guide.empty() && [&] {
                const auto &cap = n.id==e.from ? e.guide.front() : e.guide.back();
                return distanceXZ(cap,n.position) < .0001 &&
                       std::abs(cap.y() - n.position.y() - n.lift) < .0001;
            }();
            if (edge->followTerrain && !pinned && w.contains(at.x(),0,at.y()))
                n.position.setY(surface.ground(at.x(),at.y()));
            n.position.setY(n.position.y()+n.lift);
            return n;
        };
        const RoadNode from = raised(a), to = raised(b);
        const auto &start = flip ? to : from, &end = flip ? from : to;
        Line line = buildRoadPolyline(from,to,e,.5f);
        if (flip) std::reverse(line.begin(),line.end());
        const auto fit = [&] {
            return profile(line,surface,e,work,deck ? 0 : start.lift,deck ? 0 : end.lift);
        };
        bool valid = false;
        if (e.autoRoute && e.guide.empty()) {
            // Preserve artistic bends where the route already fits. Seek a
            // lower pass if the proposed path hits a cliff, water or a ridge.
            const int tolerance = std::min(e.maxCut,2);
            bool easy = true;
            int previousHeight = 0;
            for (size_t i=0; i<line.size(); ++i) {
                work.tick();
                const auto at = cell(line[i]);
                if (!w.contains(at.x(),0,at.y())) { easy = false; break; }
                const int h = surface.ground(at.x(),at.y());
                if ((i && std::abs(h-previousHeight)>1) ||
                    std::abs(h-line[i].y()) > tolerance + lift) { easy = false; break; }
                previousHeight = h;
            }
            valid = easy && fit();
            // A shortest-path frontier can discard a longer, gentler way
            // into the same cell. Try traverses before searching in that
            // case. Keep every candidate subject to the full corridor test.
            const auto p = start.position, q = end.position;
            const double direct = distanceXZ(p,q);
            const double required = std::abs(q.y()-p.y())/slopeLimit(e);
            if (!valid && required > direct && direct >= std::max(12,6*e.width)) {
                const QVector3D side(float((p.z()-q.z())/direct),0,float((q.x()-p.x())/direct));
                const double margin = std::clamp(std::ceil(direct*.45),20.,192.);
                const int count = int(std::ceil(direct*2));
                const int turns = std::min(8,int(direct/std::max(12,6*e.width)));
                for (int n=1; n<=turns && !valid; ++n) {
                    const double offset = std::sqrt(required*required-direct*direct)*.55/n;
                    if (offset > margin) continue;
                    for (int sign : {-1,1}) {
                        line.resize(count+1);
                        for (int j=0; j<=count; ++j) {
                            work.tick();
                            const double t = double(j)/count;
                            line[j] = p + (q-p)*float(t) +
                                      side*float(sign*offset*std::sin(3.141592653589793*n*t));
                        }
                        line.front() = p;
                        line.back() = q;
                        if (fit()) { valid = true; break; }
                    }
                }
            }
            if (!valid) {
                line = route(surface,start.position,end.position,e,work);
                valid = fit();
            }
        } else {
            valid = fit();
        }
        if ((work.samples += line.size()) > 2000000)
            throw std::runtime_error("道路中心线采样超过200万，请减少道路数量或缩短道路");
        if (!valid) {
            skip();
            continue;
        }
        const auto *pattern = patterns.value(e.styleId);
        // The road's authored direction defines left/right and pattern phase.
        if (flip && pattern) std::reverse(line.begin(),line.end());
        Footprint footprint = raster(w,line,e,work,pattern);
        bool unavailable = false;
        QRect bounds;
        for (auto &[key,s] : footprint) {
            const int x = w.originX + key % w.width, z = w.originZ + key / w.width;
            bounds |= QRect(x,z,1,1);
            int h = surface.ground(x,z);
            const int top = surface.fluid(x,z,h);
            if (painted) s.y = h;
            if ((top > World::MinY && (e.tunnel ? s.y+e.clearance >= h : !e.bridge || s.y <= top)) ||
                (e.autoRoute && (s.y-h > e.maxCut+lift || h-s.y > e.maxCut))) {
                s.y = World::MinY;
                unavailable = true;
            }
        }
        if (unavailable && !painted) {
            skip();
            continue;
        }
        if (unavailable) warn(QStringLiteral("贴地路遇水或岩浆已停铺，可改用桥梁或自动选线。"));
        if (painted) {
            int low = qRound(line.front().y()), jump = 0;
            for (auto &p : line) {
                jump = std::max(jump, std::abs(qRound(p.y())-low));
                low = qRound(p.y());
            }
            if (jump > 1)
                warn(QStringLiteral("贴地路相邻采样高差达 %1 格，可改用自动选线或切填整平。").arg(jump));
        }
        if (flip && !pattern) std::reverse(line.begin(),line.end());
        if (!dirty.isEmpty() && previous) {
            const auto old = previous->roadLines.constFind(e.id);
            if (old == previous->roadLines.cend() || *old != line || previous->roadBounds.value(e.id) != bounds)
                dirty |= previous->roadBounds.value(e.id).united(bounds);
        }
        out.roadLines.insert(e.id,std::move(line));
        out.roadBounds.insert(e.id,bounds);
        const Block material = block(e.surface);
        const std::vector<Tile> *tile = nullptr;
        if (pattern) {
            auto &rows = tiles[e.styleId];
            if (rows.empty()) {
                if (pattern->width<1 || pattern->width>64 || pattern->length<1 || pattern->length>64)
                    throw std::runtime_error("道路图案尺寸无效");
                rows.resize(pattern->width * pattern->length, {Air,-1});
                for (const auto &sample : pattern->samples) {
                    if (sample.x<0 || sample.z<0 || sample.x>=pattern->width || sample.z>=pattern->length)
                        throw std::runtime_error("道路采样点越界");
                    const Block value = sample.block.isEmpty() || !sample.chance ? Air : block(sample.block);
                    rows[sample.z*pattern->width + sample.x] = {value,sample.chance};
                }
            }
            tile = &rows;
        }
        for (auto [key,s] : footprint) {
            if (s.y <= World::MinY) continue;
            Block value = material;
            if (tile) {
                const auto &sample = tile->at(s.sample);
                const int x = w.originX + key%w.width, z = w.originZ + key/w.width;
                if (sample.chance >= 0)
                    value = passes(x,z,e.bendSeed,sample.chance) ? sample.material : Air;
                if (value == Air && deck) continue;
            }
            const RoadCell road{s.y, value, e.tunnel ? e.clearance : 0, s.squared, priority(e)*65+e.width,lift};
            if (!deck) {
                auto [it, inserted] = ground.try_emplace(key, road);
                if (!inserted && owns(road,it->second)) it->second = road;
                if (ground.size() > 1000000) throw std::runtime_error("道路影响超过100万地形列");
            } else {
                auto &layers = elevated[key];
                auto shared = std::find_if(layers.begin(),layers.end(),[&](auto &other) {
                    return road.y <= other.y + std::max(2,other.clearance) &&
                           other.y <= road.y + std::max(2,road.clearance);
                });
                if (shared != layers.end()) {
                    if (owns(road,*shared)) *shared = road;
                } else {
                    if (++spans > 1000000) throw std::runtime_error("桥隧覆盖超过100万格，请缩小范围");
                    layers.push_back(road);
                }
            }
        }
    }
    if (!dirty.isEmpty() && previous) {
        for (auto it = previous->roadBounds.cbegin(); it != previous->roadBounds.cend(); ++it)
            if (!out.roadBounds.contains(it.key())) dirty |= *it;
    }
    // No road writes participate in another road's ground samples. This
    // prevents an early grade from burying a later junction or stale bed.
    banks(w,out,ground,work);
    for (const auto &[key,s] : ground) {
        if (s.block == Air && s.y == surface.ground(w.originX+key%w.width,w.originZ+key/w.width)) continue;
        out.heights[key] = s.y;
        if (out.heights.size() > 1000000) throw std::runtime_error("道路影响超过100万地形列");
        if (s.block != Air) put(w.originX+key%w.width,s.y,w.originZ+key/w.width,s.block,false,true);
    }
    for (const auto &[key,layers] : elevated) {
        const int x = w.originX + key % w.width, z = w.originZ + key / w.width;
        for (const auto &s : layers) {
            put(x,s.y,z,s.block,true,true);
            out.geometryCells[w.key(x,s.y,z)] = 2;
            for (int dy = 1; dy <= s.clearance; ++dy) put(x,s.y+dy,z,Air,true,true);
        }
    }
}
} // namespace wb
