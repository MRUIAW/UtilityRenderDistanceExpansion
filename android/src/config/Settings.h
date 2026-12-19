#pragma once

#include <nlohmann/json.hpp>
#include <string>

#include "config/Limits.h"
#include "config/Particle.h"

namespace urde {

// Mobile port of the desktop mod's client Settings (client/ClientConfig.h).
// A range of 0 means "vanilla" (the native behavior for that setting).
struct Settings {
    bool  enabled           = true;
    float entityRange       = 512.0f;
    float blockEntityRange  = 512.0f;
    float terrainDetail     = 512.0f;
    float particleRange     = 512.0f;
    uint64_t particleCapacity = 16384;
    float replicationMargin = 16.0f;
    bool  squareShape       = true; // mobile hook implements the square query; circle is pending
    int   updateInterval    = 1;     // 0 = vanilla, else 1..10

    // Diagnostic switches (config file only, default on). Turning one off skips
    // installing that hook, so a crashing hook can be isolated in the field.
    bool hookActors        = true;
    bool hookBlockEntities = true;
    bool hookTerrain       = true;
    // Temporary: log the callers of the chunk-offset expansion function so the
    // host-side replication path can be identified. Off by default.
    bool diagnoseReplication = false;

    void validate() const;

    // Accepts the same keys the desktop /urdec command accepts, plus the menu's
    // string forms. Returns false and fills `error` for invalid input.
    bool setFromText(std::string const& key, std::string const& value, std::string& error);

    nlohmann::json encode() const;
    static Settings decode(nlohmann::json const& json); // throws std::invalid_argument

    int localReplicationChunksValue() const {
        return localReplicationChunks(entityRange, replicationMargin);
    }
};

} // namespace urde
