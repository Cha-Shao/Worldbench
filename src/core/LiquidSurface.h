#pragma once

#include "World.h"

namespace wb {
// Free fluid surfaces sit below the cube rim. Cell addresses, water levels,
// authored beds and Minecraft export always use the original integer voxels.
inline constexpr float LiquidHeight = 7.f / 8.f;
inline constexpr float liquidSurface(int y) { return float(y) + LiquidHeight; }

inline bool isWaterBlock(const World &w, Block b) {
    return b == Water || (b >= BlockCount && w.palette[b].name == u"minecraft:water");
}
inline bool isLiquidBlock(const World &w, Block b) {
    return isWaterBlock(w, b) || (b >= BlockCount && w.palette[b].name == u"minecraft:lava");
}
inline bool freeLiquidTop(const World &w, Block above) {
    return above == Air || (!isLiquidBlock(w, above) &&
           (w.isAir(above) || !w.models[above]->full || w.models[above]->translucent));
}

// Retain contact at the base of every stacked block. At a step the higher
// column exposes a short vertical strip immediately below the next cell.
template<class Sample>
float liquidCellHeight(const World &w, Block b, int x, int y, int z, const Sample &sample) {
    return isLiquidBlock(w, b) && freeLiquidTop(w, sample(x, y + 1, z)) ? LiquidHeight : 1.f;
}

// Return the bottom of the visible side in cell coordinates. A value of
// one culls it. Solid banks keep their own UVs where lowered lava exposes them.
template<class Sample>
float faceBase(const World &w, Block b, float height, Block neighbor, int x, int y, int z,
               bool lateral, const Sample &sample) {
    if (neighbor == Air)
        return 0.f;
    const bool same = b == neighbor || (isWaterBlock(w, b) && isWaterBlock(w, neighbor));
    if (!w.models[b]->hidesFace(*w.models[neighbor], same) && !(same && isLiquidBlock(w, b)))
        return 0.f;
    if (lateral && height == 1.f && isLiquidBlock(w, neighbor) && freeLiquidTop(w, sample(x,y+1,z)))
        return isLiquidBlock(w, b) ? LiquidHeight : 0.f;
    return 1.f;
}
} // namespace wb
