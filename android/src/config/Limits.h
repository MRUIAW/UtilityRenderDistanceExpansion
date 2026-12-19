#pragma once

#include <cmath>
#include <stdexcept>
#include <string>

namespace urde {

// Synced with the desktop mod's src/range/Limits.h.
inline constexpr int   MaxChunks       = 34; // 512 blocks + default margin
inline constexpr float MaxBlocks       = 512.0f;
inline constexpr int   MaxServerChunks = 32;

constexpr int requiredLocalChunks(float entityRange, float margin) {
    if (entityRange <= 0) return 0;
    double range         = double(entityRange) + double(margin);
    int    farthestSquared = 0;
    int    maxOffset     = int(range / 16.0) + 2;
    for (int x = 0; x <= maxOffset; ++x)
        for (int z = 0; z <= maxOffset; ++z) {
            int  gapX      = x * 16 > 8 ? x * 16 - 8 : 0;
            int  gapZ      = z * 16 > 8 ? z * 16 - 8 : 0;
            bool intersects = double(gapX * gapX + gapZ * gapZ) <= range * range;
            int  squared    = x * x + z * z;
            if (intersects && squared > farthestSquared) farthestSquared = squared;
        }
    int radius = 0;
    while (radius * radius < farthestSquared) ++radius;
    return radius;
}

constexpr int localReplicationChunks(float entityRange, float margin) {
    int radius = requiredLocalChunks(entityRange, margin);
    return radius >= 5 ? radius : 0;
}

constexpr bool replicationFits(float entityRange, float margin) {
    return requiredLocalChunks(entityRange, margin) <= MaxChunks;
}

constexpr int diskCount(int radius) {
    int count = 0;
    for (int x = -radius; x <= radius; ++x)
        for (int z = -radius; z <= radius; ++z)
            if (x * x + z * z <= radius * radius) ++count;
    return count;
}

static_assert(diskCount(8) == 197);
static_assert(localReplicationChunks(128, 16) == 10);
static_assert(diskCount(10) == 317);
static_assert(localReplicationChunks(512, 16) == MaxChunks);
static_assert(diskCount(34) == 3625);
static_assert(replicationFits(512, 16));
static_assert(!replicationFits(512, 512));

inline bool parseFloat(std::string const& text, float& out) {
    if (text.empty()) return false;
    try {
        std::size_t used = 0;
        float       v    = std::stof(text, &used);
        if (used != text.size() || !std::isfinite(v)) return false;
        out = v;
        return true;
    } catch (...) { return false; }
}

inline void validateRange(float value, float max) {
    if (!std::isfinite(value) || value < 0 || value > max)
        throw std::invalid_argument("range outside allowed bounds");
}

inline void validateMargin(float value) {
    if (!std::isfinite(value) || value < 0 || value > MaxBlocks)
        throw std::invalid_argument("replication margin outside allowed bounds");
}

} // namespace urde
