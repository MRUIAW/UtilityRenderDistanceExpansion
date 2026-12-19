#include "config/Settings.h"

#include "config/Limits.h"
#include "config/Particle.h"

#include <cmath>
#include <stdexcept>

namespace urde {
namespace {
float readRange(nlohmann::json const& json, char const* key) {
    if (!json.contains(key)) throw std::invalid_argument(std::string("missing key: ") + key);
    auto const& field = json.at(key);
    if (field.is_string()) {
        if (field.get<std::string>() == "vanilla") return 0.0f;
        throw std::invalid_argument(std::string(key) + ": expected number or \"vanilla\"");
    }
    if (!field.is_number()) throw std::invalid_argument(std::string(key) + ": expected number or \"vanilla\"");
    double value = field.get<double>();
    if (!std::isfinite(value) || value < 0 || value > MaxBlocks)
        throw std::invalid_argument(std::string(key) + ": outside allowed bounds");
    float result = static_cast<float>(value);
    if (value > 0 && result == 0) throw std::invalid_argument(std::string(key) + ": not representable");
    return result;
}
nlohmann::json rangeJson(float value) {
    if (value == 0) return "vanilla";
    return value;
}
int readInterval(nlohmann::json const& json) {
    if (!json.contains("update_interval")) return 1;
    auto const& field = json.at("update_interval");
    if (field.is_string() && field.get<std::string>() == "vanilla") return 0;
    if (!field.is_number_integer()) throw std::invalid_argument("update_interval: expected integer");
    int value = field.get<int>();
    if (value < 0 || value > 10) throw std::invalid_argument("update_interval: 0..10");
    return value;
}
} // namespace

void Settings::validate() const {
    validateRange(entityRange, MaxBlocks);
    validateRange(blockEntityRange, MaxBlocks);
    validateRange(terrainDetail, MaxBlocks);
    validateRange(particleRange, MaxBlocks);
    particle::validateCapacity(particleCapacity);
    validateMargin(replicationMargin);
    if (updateInterval < 0 || updateInterval > 10)
        throw std::invalid_argument("update_interval must be 0..10");
    if (!replicationFits(entityRange, replicationMargin))
        throw std::invalid_argument("entity_range plus replication_margin exceeds the 34-chunk local limit");
}

bool Settings::setFromText(std::string const& key, std::string const& value, std::string& error) {
    try {
        auto assignRange = [&](float& target) {
            if (value == "vanilla") { target = 0.0f; return; }
            float parsed = 0;
            if (!parseFloat(value, parsed)) throw std::invalid_argument(key + ": expected a number or vanilla");
            target = parsed;
        };
        if (key == "enabled") {
            if (value == "true") enabled = true;
            else if (value == "false") enabled = false;
            else throw std::invalid_argument("enabled: expected true/false");
        } else if (key == "entity_range") assignRange(entityRange);
        else if (key == "block_entity_range") assignRange(blockEntityRange);
        else if (key == "terrain_detail") assignRange(terrainDetail);
        else if (key == "particle_range") assignRange(particleRange);
        else if (key == "particle_capacity") particleCapacity = particle::parseCapacity(value);
        else if (key == "replication_margin") assignRange(replicationMargin);
        else if (key == "entity_shape") {
            if (value == "circle") squareShape = false;
            else if (value == "square") squareShape = true;
            else throw std::invalid_argument("entity_shape: expected circle or square");
        } else if (key == "update_interval") {
            if (value == "vanilla") updateInterval = 0;
            else {
                float parsed = 0;
                if (!parseFloat(value, parsed) || std::floor(parsed) != parsed)
                    throw std::invalid_argument("update_interval: expected whole number");
                updateInterval = static_cast<int>(parsed);
            }
        } else if (key == "hook_actors") {
            if (value == "true") hookActors = true;
            else if (value == "false") hookActors = false;
            else throw std::invalid_argument("hook_actors: expected true/false");
        } else if (key == "hook_block_entities") {
            if (value == "true") hookBlockEntities = true;
            else if (value == "false") hookBlockEntities = false;
            else throw std::invalid_argument("hook_block_entities: expected true/false");
        } else if (key == "hook_terrain") {
            if (value == "true") hookTerrain = true;
            else if (value == "false") hookTerrain = false;
            else throw std::invalid_argument("hook_terrain: expected true/false");
        } else if (key == "diagnose_replication") {
            if (value == "true") diagnoseReplication = true;
            else if (value == "false") diagnoseReplication = false;
            else throw std::invalid_argument("diagnose_replication: expected true/false");
        } else throw std::invalid_argument("unknown setting: " + key);

        // Validate the whole candidate, never just the edited field.
        validate();
        return true;
    } catch (std::exception const& e) {
        error = e.what();
        return false;
    }
}

nlohmann::json Settings::encode() const {
    return nlohmann::json{
        {"version", 1},
        {"enabled", enabled},
        {"entity_range", rangeJson(entityRange)},
        {"block_entity_range", rangeJson(blockEntityRange)},
        {"terrain_detail", rangeJson(terrainDetail)},
        {"particle_range", rangeJson(particleRange)},
        {"particle_capacity", particle::encodeCapacity(particleCapacity)},
        {"entity_shape", squareShape ? "square" : "circle"},
        {"replication_margin", replicationMargin},
        {"update_interval", updateInterval == 0 ? nlohmann::json("vanilla") : nlohmann::json(updateInterval)},
        {"hook_actors", hookActors},
        {"hook_block_entities", hookBlockEntities},
        {"hook_terrain", hookTerrain},
        {"diagnose_replication", diagnoseReplication},
    };
}

Settings Settings::decode(nlohmann::json const& json) {
    if (!json.is_object()) throw std::invalid_argument("config must be a JSON object");
    Settings result;
    if (json.contains("enabled")) {
        if (!json.at("enabled").is_boolean()) throw std::invalid_argument("enabled: expected boolean");
        result.enabled = json.at("enabled").get<bool>();
    }
    result.entityRange       = readRange(json, "entity_range");
    result.blockEntityRange  = readRange(json, "block_entity_range");
    result.terrainDetail     = readRange(json, "terrain_detail");
    if (json.contains("particle_range")) result.particleRange = readRange(json, "particle_range");
    if (json.contains("particle_capacity")) result.particleCapacity = particle::readCapacity(json, "particle_capacity");
    if (json.contains("replication_margin")) {
        auto const& field = json.at("replication_margin");
        if (!field.is_number()) throw std::invalid_argument("replication_margin: expected number");
        result.replicationMargin = field.get<float>();
    }
    if (json.contains("entity_shape")) {
        auto const& shape = json.at("entity_shape");
        if (!shape.is_string()) throw std::invalid_argument("entity_shape: expected circle or square");
        auto text = shape.get<std::string>();
        if (text == "square") result.squareShape = true;
        else if (text != "circle") throw std::invalid_argument("entity_shape: expected circle or square");
    }
    result.updateInterval = readInterval(json);
    auto readBool = [&](char const* key, bool& target) {
        if (!json.contains(key)) return;
        auto const& field = json.at(key);
        if (!field.is_boolean()) throw std::invalid_argument(std::string(key) + ": expected boolean");
        target = field.get<bool>();
    };
    readBool("hook_actors", result.hookActors);
    readBool("hook_block_entities", result.hookBlockEntities);
    readBool("hook_terrain", result.hookTerrain);
    readBool("diagnose_replication", result.diagnoseReplication);
    result.validate();
    return result;
}

} // namespace urde
