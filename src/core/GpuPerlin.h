#pragma once
#include <cstdint>
namespace wb {
// A contiguous strip of an unwarped Perlin field. The CPU remains available
// on systems without a hardware compute device and after a device reset.
struct PerlinStrip {
    int x, z, width, rows;
    float stepX, stepZ, frequency, lacunarity, persistence;
    uint32_t seed, octaves;
};
bool computePerlin(const PerlinStrip &strip, float *result);
} // namespace wb
