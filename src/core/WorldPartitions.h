#pragma once
#include <QJsonObject>
#include <QRect>
#include <cstdint>
#include <vector>

namespace wb {
// One owner per Minecraft chunk, shared by snapshots. Region IDs are stable
// strings on disk; the compact slots below are only for this immutable layout.
struct WorldPartitions {
    struct Region {
        QString id;
        QRect area;
        bool extend = true, unloaded = false;
    };
    QRect bounds;
    std::vector<Region> regions;
    std::vector<uint16_t> owners;
    int stride = 0;
    bool sparse = false, restrictExtension = false;

    int owner(int x, int z) const {
        if (!bounds.contains(x,z)) return -1;
        return int(owners[size_t((z-bounds.y()) / 16) * stride + (x-bounds.x()) / 16]) - 1;
    }
    bool visible(int x, int z) const {
        const int index = owner(x,z);
        return index >= 0 && !regions[index].unloaded;
    }
    bool acceptsTerrain(int x, int z, int sourceX, int sourceZ) const {
        if (!restrictExtension) return true;
        const int index = owner(x,z);
        return index >= 0 && (regions[index].extend || regions[index].area.contains(sourceX, sourceZ));
    }
};
}
