#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace wb {
// Gradient noise with a quintic fade. A coordinate hash avoids a short
// repeating permutation tile on large maps, including negative coordinates.
inline double perlin2D(double x, double z, uint32_t seed) {
    const auto ix = int64_t(std::floor(x)), iz = int64_t(std::floor(z));
    const double u = x - ix, v = z - iz;
    auto fade = [](double t) { return t*t*t*(t*(t*6-15)+10); };
    auto dot = [&](int dx, int dz) {
        uint32_t h = uint32_t(ix+dx)*0x8da6b343u ^ uint32_t(iz+dz)*0xd8163841u ^ seed;
        h ^= h>>16; h *= 0x7feb352du; h ^= h>>15; h *= 0x846ca68bu; h ^= h>>16;
        constexpr double d = .7071067811865475;
        constexpr double gradients[][2] = {{1,0},{d,d},{0,1},{-d,d},{-1,0},{-d,-d},{0,-1},{d,-d}};
        const auto &g = gradients[h & 7];
        return (u-dx)*g[0]+(v-dz)*g[1];
    };
    const double s = fade(u);
    return std::clamp(.5+.7071067811865475*std::lerp(std::lerp(dot(0,0),dot(1,0),s),
        std::lerp(dot(0,1),dot(1,1),s),fade(v)),0.,1.);
}
}
