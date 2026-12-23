#pragma once
#include "Mesh.h"
#include <algorithm>

namespace wb {
// A bounded flood stores the strongest lamp, plus the axes along which
// it travelled. Reject light that wrapped around a cube to its back face.
struct BlockLight {
    uint8_t level = 0, hue = 0, travel = 0;
    static uint8_t tint(const QString &name) {
        const auto id=QStringView(name).mid(10);
        if (id.startsWith(u"soul_")) return 1;
        if (id==u"sea_lantern") return 2;
        if (id==u"end_rod") return 3;
        if (id==u"end_gateway" || id==u"end_portal") return 4;
        if (id==u"nether_portal" || id==u"respawn_anchor") return 5;
        if (id==u"amethyst_cluster" || id==u"pearlescent_froglight") return 6;
        if (id==u"sea_pickle" || id==u"verdant_froglight") return 7;
        if (id==u"glow_lichen") return 8;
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
    BlockLight step(int dx,int dy,int dz) const {
        const int bit=dx? (dx>0?1:2) : dy? (dy>0?4:8) : (dz>0?16:32);
        return {uint8_t(level-1),hue,uint8_t(travel|bit)};
    }
    float material(float nx,float ny,float nz) const {
        if (!level || level>World::LavaReach) return 1.f;
        if ((nx>.9f && (travel&1)) || (nx<-.9f && (travel&2)) ||
            (ny>.9f && (travel&4)) || (ny<-.9f && (travel&8)) ||
            (nz>.9f && (travel&16)) || (nz<-.9f && (travel&32))) return 1.f;
        const float strength=float(level)/World::LavaReach;
        const auto c=color()*(255.f*strength*strength);
        const int rgb=qRound(c.x()) | (qRound(c.y())<<8) | (qRound(c.z())<<16);
        return Vertex::Incident+float(std::min(rgb,0xfffffa));
    }
};
}
