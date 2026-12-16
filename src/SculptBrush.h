#pragma once
#include "core/WorldCreation.h"
#include <QJsonArray>
#include <QVariantMap>
#include <cmath>
#include <map>
#include <unordered_map>
#include <set>
#include <unordered_set>

namespace wb::sculpt {
using Cell = std::tuple<int, int, int>;
inline Cell cell(QVector3D p) {
    return {qRound(p.x()), qRound(p.y()), qRound(p.z())};
}
inline QVector3D point(Cell p) {
    auto [x, y, z] = p;
    return {float(x), float(y), float(z)};
}
inline int major(QVector3D normal) {
    const int k = std::abs(normal.x()) > std::abs(normal.y()) ? 0 : 1;
    return std::abs(normal[k]) > std::abs(normal.z()) ? k : 2;
}
inline QVector3D axis(int k) {
    QVector3D v;
    v[k] = 1;
    return v;
}
inline bool planar(const QString &mode) {
    return mode == "flatten" || mode == "trim" || mode == "fill";
}
inline bool readVector(const QVariant &v, QVector3D &p, bool integral = true) {
    auto a = QJsonArray::fromVariantList(v.toList());
    if (a.size() != 3)
        return false;
    for (int i = 0; i < 3; ++i) {
        double n = a[i].toDouble(5000);
        if (!std::isfinite(n) || std::abs(n) > 4096 || (integral && n != std::round(n)))
            return false;
        p[i] = float(n);
    }
    return true;
}

// Each dab reads a fixed snapshot. The changes are folded into the editable
// parts by the same transaction as block editing and the rest of the stroke.
struct Brush {
    QString mode, tip, material;
    int radius;
    float strength;
    bool invert;
    struct Hash {
        size_t operator()(Cell p) const {
            auto [x, y, z] = p;
            return qHashMulti(0, x, y, z);
        }
    };
    std::unordered_map<Cell, const StructureBlock *, Hash> occupied;
    const StructureAsset *base = nullptr;
    const std::vector<uint32_t> *dense = nullptr;
    std::map<Cell, QString> changes;
    std::unordered_set<Cell, Hash> erosion;
    int lowest = 0;
    static constexpr int maxChanges = 200000;

    const StructureBlock *at(QVector3D p) const {
        const auto key = cell(p);
        auto it = occupied.find(key);
        if (it != occupied.end())
            return it->second;
        if (!dense)
            return nullptr;
        auto [x, y, z] = key;
        x -= qRound(base->modelOrigin.x());
        y -= qRound(base->modelOrigin.y());
        z -= qRound(base->modelOrigin.z());
        if (x < 0 || x >= base->width || y < 0 || y >= base->height || z < 0 || z >= base->depth)
            return nullptr;
        auto i = (*dense)[(x * base->height + y) * base->depth + z];
        return i ? &base->blocks[i - 1] : nullptr;
    }
    void write(QVector3D p, const QString &state = {}) {
        auto b = at(p);
        if (b && (!b->nbt.isEmpty() || b->state == state))
            return;
        if (!b && state.isEmpty())
            return;
        changes[cell(p)] = state;
    }
    float weight(float distance) const {
        float t = distance / (radius - .5f);
        if (t > 1)
            return 0;
        if (tip == "soft")
            return (1 - t) * (1 - t) * (1 + 2 * t);
        return 1;
    }
    bool accepts(QVector3D p, float amount) const {
        auto [x, y, z] = cell(p);
        return amount >= 1 || (amount > 0 && qHashMulti(0, x, y, z) % 1000 < amount * 1000);
    }

    // Propagate support up pillars at zero cost. Each horizontal step costs
    // one unit of span. An isolated slab cannot support itself through a loop.
    void settleErosion() {
        if (erosion.empty())
            return;
        const int span = 1 + int((1.f - strength) * 4.f);
        // Only columns close enough to reach the brush can contribute.
        int minX = 100000, minZ = 100000, maxX = -100000, maxZ = -100000, top = lowest;
        for (auto [x, y, z] : erosion) {
            minX = std::min(minX, x - span);
            maxX = std::max(maxX, x + span);
            minZ = std::min(minZ, z - span);
            maxZ = std::max(maxZ, z + span);
            top = std::max(top, y);
        }
        std::unordered_set<Cell, Hash> supported;
        std::vector<Cell> frontier, next;
        for (const auto &[key, block] : occupied) {
            auto [x, y, z] = key;
            if (x >= minX && x <= maxX && z >= minZ && z <= maxZ &&
                (y == lowest || !block->nbt.isEmpty()))
                frontier.push_back(key);
        }
        for (int step = 0; step <= span && !frontier.empty(); ++step) {
            next.clear();
            for (auto [x, y, z] : frontier) {
                while (y <= top && occupied.contains({x, y, z}) && supported.emplace(x, y, z).second) {
                    if (step < span)
                        for (auto dir : {axis(0), -axis(0), axis(2), -axis(2)}) {
                            auto side = cell(QVector3D(x, y, z) + dir);
                            if (occupied.contains(side) && !supported.contains(side))
                                next.push_back(side);
                        }
                    ++y;
                }
            }
            frontier.swap(next);
        }

        // Resolve each column from the bottom. A deposit can occupy a vacated
        // source, even if the original material there happened to be identical.
        std::map<Cell, QString> falling;
        for (const auto &key : erosion)
            if (!supported.contains(key))
                falling.emplace(key, occupied.at(key)->state);
        // Keep the previous corner weathering for exposed, grounded tops.
        // A side slide must start in empty air and cannot displace a deposit.
        for (auto key : std::set<Cell>(erosion.begin(), erosion.end())) {
            auto p = point(key);
            if (p.y() <= lowest || !supported.contains(key) || !at(p - axis(1)) || at(p + axis(1)))
                continue;
            QVector3D slide;
            int sides = 0;
            for (auto dir : {axis(0), -axis(0), axis(2), -axis(2)}) {
                if (at(p + dir))
                    ++sides;
                else if (slide.isNull() && !at(p + dir - axis(1)))
                    slide = dir;
            }
            if (!slide.isNull() && (sides < 2 || (sides == 2 && strength >= .8f))) {
                if (falling.try_emplace(cell(p + slide), occupied.at(key)->state).second)
                    changes[key] = {};
            }
        }
        for (const auto &[key, state] : falling) {
            auto [x, y, z] = key;
            int dst = y;
            while (dst > lowest) {
                Cell below{x, dst - 1, z};
                auto change = changes.find(below);
                if (change != changes.end() ? !change->second.isEmpty() : occupied.contains(below))
                    break;
                --dst;
            }
            if (dst == y)
                continue;
            if (occupied.contains(key))
                changes[key] = {};
            if (dst > lowest)
                changes[{x, dst, z}] = state;
        }
    }

    // Rasterize the tangent disk along the dominant axis. Each column uses the
    // signed, continuous plane equation, including on overhangs and slopes.
    void surface(QVector3D center, QVector3D normal, QVector3D anchor) {
        int k = major(normal);
        auto out = axis(k) * (normal[k] < 0 ? -1.f : 1.f);
        auto u = axis((k + 1) % 3), v = axis((k + 2) % 3);
        const bool plane = planar(mode);
        if (!plane)
            anchor = center;
        const float facing = QVector3D::dotProduct(out, normal);
        const auto projected = center - normal * QVector3D::dotProduct(center - anchor, normal);
        if ((projected - center).length() > radius)
            return;
        const auto origin = point(cell(projected));
        const auto tangent = QVector3D::crossProduct(normal, u).normalized();
        const auto bitangent = QVector3D::crossProduct(normal, tangent);
        const int span = tip == "box" ? int(std::ceil(1.42f * radius)) : radius;
        for (int i = -span; i <= span; ++i)
            for (int j = -span; j <= span; ++j) {
                auto base = origin + u * i + v * j;
                const auto target = base - out * (QVector3D::dotProduct(base - anchor, normal) / facing);
                const auto delta = target - projected;
                const float dist = tip == "box" ? std::max(std::abs(QVector3D::dotProduct(delta, tangent)),
                                                           std::abs(QVector3D::dotProduct(delta, bitangent)))
                                                : delta.length();
                float w = weight(dist);
                if (w <= 0)
                    continue;
                base = point(cell(target));
                // Find the frontmost surface, never fill an empty column or
                // excavate across an air gap into the back wall.
                int top = plane ? radius : radius - 1;
                while (top >= -radius && !at(base + out * top))
                    --top;
                if (top < -radius || at(base + out * (top + 1)))
                    continue;
                auto p = base + out * top;
                const auto *source = at(p);
                if (!source || !source->nbt.isEmpty())
                    continue;
                int goal = top;
                const float falloff = std::max(0.f, 1.f - dist / (radius - .5f));
                if (mode == "paint") {
                    if (dist < .5f || accepts(base, w * strength))
                        write(p, material);
                    continue;
                }
                if (plane) {
                    if ((mode == "trim" && top <= 0) || (mode == "fill" && top >= 0))
                        continue;
                    goal -= qRound(top * w * strength);
                } else if (mode == "polish") {
                    int sum = 0, count = 0;
                    for (auto dir : {u, -u, v, -v}) {
                        int h = 2;
                        while (h >= -2 && !at(p + dir + out * h))
                            --h;
                        if (h >= -2 && !at(p + dir + out * (h + 1))) {
                            sum += h;
                            ++count;
                        }
                    }
                    if (count)
                        goal += qRound(float(sum) / count * w * strength);
                } else {
                    float rate = mode == "clay"     ? std::min(1.f, falloff * 4)
                                 : mode == "crease" ? std::max(0.f, falloff * 3 - 2)
                                                    : falloff * (2 - falloff);
                    int depth = qRound(std::max(1.f, radius * .42f) * strength * w * rate);
                    if (dist < .5f)
                        depth = std::max(1, depth);
                    if (mode == "clay")
                        goal = invert ? std::min(top, -depth) : std::max(top, depth);
                    else
                        goal += (invert != (mode == "crease")) ? -depth : depth;
                }
                for (int h = top; h > goal; --h) {
                    auto q = base + out * h;
                    if (!at(q) || !at(q)->nbt.isEmpty())
                        break;
                    write(q);
                }
                for (int h = top + 1; h <= goal; ++h)
                    write(base + out * h, source->state);
            }
    }

    // Resample from the unmodified volume, so moving or twisting cannot
    // overwrite a voxel that is needed by the next sample.
    void volume(QVector3D center, QVector3D normal, QVector3D drag) {
        const auto displacement = drag * strength;
        const bool move = mode == "move";
        int span = radius - 1;
        auto reach = move ? point(cell(displacement)) : QVector3D();
        QVector3D hi(span, span, span), lo = -hi;
        for (int k = 0; k < 3; ++k) {
            lo[k] += std::min(reach[k], 0.f);
            hi[k] += std::max(reach[k], 0.f);
        }
        for (int x = int(lo.x()); x <= hi.x(); ++x)
            for (int y = int(lo.y()); y <= hi.y(); ++y)
                for (int z = int(lo.z()); z <= hi.z(); ++z) {
                    const QVector3D d{float(x), float(y), float(z)}, p = center + d;
                    auto q = d;
                    if (move && !displacement.isNull())
                        q -= displacement *
                             std::clamp(QVector3D::dotProduct(d, displacement) / displacement.lengthSquared(),
                                        0.f, 1.f);
                    const float dist = tip == "box"
                                           ? std::max({std::abs(q.x()), std::abs(q.y()), std::abs(q.z())})
                                           : q.length();
                    const float w = weight(dist);
                    if (w <= 0)
                        continue;
                    const auto b = at(p);
                    if (b && !b->nbt.isEmpty())
                        continue;
                    if (move || mode == "pinch" || mode == "twist") {
                        const float t = dist / (radius - .5f);
                        float f = w * (1 - t * t) * (1 - t * t);
                        auto src = p;
                        if (move)
                            src -= displacement * f;
                        else {
                            auto lateral = d - normal * QVector3D::dotProduct(normal, d);
                            const float a = f * strength * (invert ? -1.f : 1.f);
                            if (mode == "pinch")
                                src += lateral * a * 1.5f;
                            else
                                src += lateral * (std::cos(a) - 1) +
                                       QVector3D::crossProduct(normal, lateral) * std::sin(a);
                        }
                        auto from = at(src);
                        if (!from || from->nbt.isEmpty())
                            write(p, from ? from->state : QString());
                        continue;
                    }
                    if (dist > 0 && !accepts(p, w * strength))
                        continue;
                    if (mode == "erode") {
                        if (b)
                            erosion.insert(cell(p));
                        continue;
                    }
                    if (mode == "add" || mode == "carve") {
                        if (!b && mode == "add")
                            write(p, material);
                        if (b && mode == "carve")
                            write(p);
                        continue;
                    }
                    int neighbours = 0;
                    QString state;
                    for (int k = 0; k < 3; ++k)
                        for (float sign : {-1.f, 1.f}) {
                            auto dir = axis(k) * sign;
                            if (auto other = at(p + dir)) {
                                ++neighbours;
                                if (other->nbt.isEmpty())
                                    state = other->state;
                            }
                        }
                    if (mode == "smooth") {
                        // A weighted 3x3x3 neighbourhood rounds exposed ridges.
                        // A flat one-cell sheet still has four axial supports.
                        if ((b && neighbours >= 4) || (!b && neighbours < 3))
                            continue;
                        int score = neighbours * 3;
                        for (int i = -1; i <= 1; ++i)
                            for (int j = -1; j <= 1; ++j)
                                for (int k = -1; k <= 1; ++k) {
                                    int order = std::abs(i) + std::abs(j) + std::abs(k);
                                    if (order > 1 && at(p + QVector3D(i, j, k)))
                                        score += 4 - order;
                                }
                        if (b && score < 22)
                            write(p);
                        if (!b && score > 28 && !state.isEmpty())
                            write(p, state);
                    } else if (mode == "inflate" && b && neighbours < 6) {
                        if (invert)
                            write(p);
                        else
                            for (int k = 0; k < 3; ++k)
                                for (float sign : {-1.f, 1.f}) {
                                    auto dst = p + axis(k) * sign;
                                    if (!at(dst))
                                        write(dst, b->state);
                                }
                    }
                }
    }
};
} // namespace wb::sculpt
