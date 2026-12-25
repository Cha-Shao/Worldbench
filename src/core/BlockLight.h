#pragma once
#include "Mesh.h"
#include <array>
#include <atomic>
#include <functional>

namespace wb {
// Shared emission palette for voxel rays and the distant heightfield.
struct BlockLight {
    uint8_t level = 0, hue = 0;
    static uint8_t tint(const QString &name) {
        const auto id=QStringView(name).mid(10);
        if (id.startsWith(u"soul_")) return 1;
        if (id==u"sea_lantern" || id==u"beacon" || id==u"conduit") return 2;
        if (id==u"end_rod" || id==u"light") return 3;
        if (id==u"end_gateway" || id==u"end_portal") return 4;
        if (id==u"nether_portal" || id==u"respawn_anchor" || id==u"crying_obsidian" || id==u"dragon_egg") return 5;
        if (id==u"amethyst_cluster" || id.endsWith(u"_amethyst_bud") || id==u"pearlescent_froglight") return 6;
        if (id==u"sea_pickle" || id==u"verdant_froglight") return 7;
        if (id==u"glow_lichen" || id.startsWith(u"sculk_") || id==u"calibrated_sculk_sensor" ||
            id==u"ender_chest" || id==u"end_portal_frame" || id==u"enchanting_table") return 8;
        if (id.contains(u"redstone") && id!=u"redstone_lamp") return 9;
        if (id==u"glowstone" || id==u"ochre_froglight" || id.startsWith(u"cave_vines")) return 10;
        if (id==u"shroomlight" || id==u"jack_o_lantern" || id==u"fire") return 11;
        if (id==u"lava" || id==u"lava_cauldron" || id==u"magma_block") return 0;
        return 12; // lamps, torches, furnaces and candle flames
    }
    QVector3D color() const {
        static const QVector3D colors[]={
            {1,.31f,.067f},{.08f,.69f,1},{.63f,.91f,1},{1,1,1},
            {.36f,.62f,1},{.65f,.18f,1},{.96f,.57f,1},{.54f,1,.48f},
            {.35f,.94f,.81f},{1,.045f,.025f},{1,.80f,.38f},{1,.43f,.12f},{1,.63f,.26f}};
        return colors[hue];
    }
};

// Bin exposed emitters during mesh construction, never by rescanning
// visible triangles on the render thread. Keep unlike hues separate.
struct HazeBins {
    struct Bin { QVector3D center; float sum = 0; int count = 0; };
    std::map<std::array<int,4>, Bin> bins;
    void add(const World &w, Block b, int x, int y, int z, float strength) {
        if (strength <= 0) return;
        auto &bin = bins[{floorDiv(x,3),floorDiv(y,3),floorDiv(z,3),BlockLight::tint(w.palette[b].name)}];
        bin.center += QVector3D(x+.5f,y+.5f,z+.5f)*strength;
        bin.sum += strength;
        ++bin.count;
    }
    void finish(ChunkMesh &mesh) const {
        mesh.emitters.reserve(bins.size());
        for (const auto &[key, bin] : bins) {
            const auto rgb = BlockLight{0,uint8_t(key[3])}.color();
            mesh.emitters.push_back({bin.center/bin.sum,rgb*std::min(2.f,bin.sum),bin.count==1});
        }
    }
};

// Spatially indexed emitters. No ray storage or per-frame work for unlit meshes.
// Chunks, instanced models, structure previews and sculpt tiles use the same solver.
struct VoxelLights {
    struct Source {
        int x, y, z;
        BlockLight lamp;
    };
    using Key = std::array<int, 3>;
    static constexpr int tile = 32;
    std::map<Key, std::vector<Source>> buckets;

    static Key key(int x, int y, int z) { return {floorDiv(x, tile), floorDiv(y, tile), floorDiv(z, tile)}; }
    void add(const World &w, int x, int y, int z, Block b, int power = -1) {
        if (power < 0) {
            if (w.models[b]->emission <= 0)
                return;
            power = std::clamp(qRound(w.models[b]->emission * World::LavaReach), 1, World::LavaReach);
        }
        if (power > 0)
            buckets[key(x, y, z)].push_back({x, y, z, {uint8_t(power), BlockLight::tint(w.palette[b].name)}});
    }
    struct Receiver {
        int index;
        Key p; // cell immediately outside the face
        int axis, sign;
        float material = 1.f;
    };
    using Receivers = std::map<Key, std::vector<Receiver>>;
    enum class Pass { Full, Preview };
    void illuminate(const World &w, Receivers &faces, const std::function<Block(int, int, int)> &sample,
                    Pass pass = Pass::Full, const std::atomic_bool *cancelled = nullptr, ChunkMesh *mesh = nullptr) const;
    void illuminate(const World &w, ChunkMesh &mesh, const std::function<Block(int, int, int)> &sample) const;
};
} // namespace wb
