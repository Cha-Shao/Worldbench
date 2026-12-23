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
bool alongX(QVector3D a, QVector3D b) {
    return std::abs(b.x() - a.x()) >= std::abs(b.z() - a.z());
}
bool paint(const RoadEdge &e) {
    return e.followTerrain && !e.bridge && !e.tunnel && !e.autoRoute;
}
double slopeLimit(const RoadEdge &e) {
    return std::tan(double(e.maxSlope) * 3.141592653589793 / 180.);
}
} // namespace

bool validateRoadGuide(const RoadEdge &e, QString &error) {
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
    if (!validateRoadGuide(head, error) || !validateRoadGuide(tail, error)) return false;
    const auto label = QStringLiteral("道路节点 · %1").arg(state.roadNodes.size() + 1);
    state.roadNodes.push_back({newNodeId, label, line[best], true, edge->styleId});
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
            range.limit(h - e.maxCut, h + e.maxCut);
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
                queue.emplace(cost + std::hypot(x-goal.x(), z-goal.y()), dest);
            }
    }
    return {};
}


// Project a smooth profile into the feasible intervals in both directions.
// Averaging the two feasible profiles is still feasible, pins both junctions
// and avoids favouring whichever endpoint was dragged first.
bool profile(Line &line, const Surface &surface, const RoadEdge &e, Work &work) {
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
        else if (!e.bridge && !e.tunnel && e.guide.empty())
            p.setY(float(.65 * h + .35 * p.y()));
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
};
using Footprint = std::unordered_map<int,Section>;

// A cap is shared between adjacent sections. Choose the nearest sample, not
// the earliest stamp, or every ramp ends up short by half a road width.
Footprint raster(const World &w, const Line &line, const RoadEdge &e, Work &work) {
    Footprint result;
    auto add = [&](int x, int z, int y, float dist) {
        if (!w.contains(x,0,z)) return;
        auto [it,fresh] = result.try_emplace(w.column(x,z), Section{dist,y});
        auto &s = it->second;
        if (!fresh && (dist < s.squared || (dist == s.squared && y < s.y))) s = {dist,y};
        if (result.size() > 1000000) throw std::runtime_error("道路影响超过100万地形列");
    };
    const float radius = e.width * .5f;
    const float shift = e.width % 2 ? 0.f : .5f;
    QPoint last;
    int previous = 0;
    bool initial = true;
    auto stamp = [&](QVector3D p, bool horizontal) {
        work.tick();
        int y = qRound(p.y());
        if (e.width == 1) {
            QPoint pt = cell(p);
            if (!initial && pt.x() != last.x() && pt.y() != last.y()) {
                // Always use the same shoulder at a diagonal step, even on
                // reversal or after a split at exactly this sample.
                const bool right = pt.x() > last.x();
                add(right ? pt.x() : last.x(), right ? last.y() : pt.y(), std::min(y,previous), 1.f);
            }
            const float dx = pt.x()-p.x(), dz = pt.y()-p.z();
            add(pt.x(),pt.y(),y,dx*dx+dz*dz);
            last = pt;
            previous = y;
            initial = false;
            return;
        }
        const float centerX = p.x() + (horizontal ? 0 : shift);
        const float centerZ = p.z() + (horizontal ? shift : 0);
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
                add(x,z,y,dx*dx+dz*dz);
            }
        }
    };
    stamp(line.front(),alongX(line[0],line[1]));
    for (size_t i=1; i<line.size(); ++i) {
        const auto a = line[i-1], b = line[i];
        const bool horizontal = alongX(a,b);
        // Sparse A* vertices and stretched guides can be over a block apart.
        const int count = std::max(1,int(std::ceil(distanceXZ(a,b)/.75)));
        for (int j=1; j<count; ++j) stamp(a+(b-a)*(float(j)/count),horizontal);
        stamp(b,horizontal);
    }
    return result;
}

struct RoadCell {
    int y;
    Block block;
    int clearance;
    float distance;
    int rank;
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
} // namespace

void generateRoads(const World &w, GeneratedCreation &out, QRect &dirty,
                   const std::function<uint32_t(const QString &)> &block,
                   const std::function<void(int,int,int,uint32_t,bool,bool)> &put,
                   const std::function<void()> &checkpoint) {
    Work work{checkpoint};
    Surface surface{w,out};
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
        const RoadEdge &e = *edge;
        const auto &a = *nodes.value(e.from), &b = *nodes.value(e.to);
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
        Line line;
        if (e.autoRoute && e.guide.empty()) {
            line = route(surface, flip ? b.position : a.position, flip ? a.position : b.position, e,work);
        } else {
            line = buildRoadPolyline(a,b,e,.5f);
            if (flip) std::reverse(line.begin(),line.end());
        }
        if ((work.samples += line.size()) > 2000000)
            throw std::runtime_error("道路中心线采样超过200万，请减少道路数量或缩短道路");
        if (!profile(line,surface,e,work)) {
            skip();
            continue;
        }
        Footprint footprint = raster(w,line,e,work);
        bool unavailable = false;
        QRect bounds;
        for (auto &[key,s] : footprint) {
            const int x = w.originX + key % w.width, z = w.originZ + key / w.width;
            bounds |= QRect(x,z,1,1);
            int h = surface.ground(x,z);
            const int top = surface.fluid(x,z,h);
            if (painted) s.y = h;
            if ((top > World::MinY && (e.tunnel ? s.y+e.clearance >= h : !e.bridge || s.y <= top)) ||
                (e.autoRoute && std::abs(s.y-h) > e.maxCut)) {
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
        if (flip) std::reverse(line.begin(),line.end());
        if (!dirty.isEmpty() && previous) {
            const auto old = previous->roadLines.constFind(e.id);
            if (old == previous->roadLines.cend() || *old != line || previous->roadBounds.value(e.id) != bounds)
                dirty |= previous->roadBounds.value(e.id).united(bounds);
        }
        out.roadLines.insert(e.id,std::move(line));
        out.roadBounds.insert(e.id,bounds);
        const Block material = block(e.surface);
        for (auto [key,s] : footprint) {
            if (s.y <= World::MinY) continue;
            const RoadCell road{s.y, material, e.tunnel ? e.clearance : 0, s.squared, priority(e)*65+e.width};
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
    for (const auto &[key,s] : ground) {
        out.heights[key] = s.y;
        if (out.heights.size() > 1000000) throw std::runtime_error("道路影响超过100万地形列");
        put(w.originX+key%w.width,s.y,w.originZ+key/w.width,s.block,false,true);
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
