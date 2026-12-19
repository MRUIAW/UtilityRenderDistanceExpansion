#include "ui/Menu.h"

#include "util/Log.h"

#include <pl/ModMenu.hpp>

#include "game/Runtime.h"
#include "mod/UrdeMod.h"

namespace urde::ui {
namespace {
constexpr char kModuleId[] = "urde.ranges";

void onToggle(std::string_view, bool enabled) {
    std::string error;
    auto&       store = UrdeMod::instance().config();
    if (!store.change("enabled", enabled ? "true" : "false", error)) {
        urde::log::warn("toggle rejected: {}", error);
        return;
    }
    UrdeMod::instance().applySettings();
}

void onConfigChanged(std::string_view, std::string_view key, std::string_view value) {
    std::string error;
    auto&       store = UrdeMod::instance().config();
    if (!store.change(std::string(key), std::string(value), error)) {
        urde::log::warn("rejected {}={}: {}", key, value, error);
        return;
    }
    UrdeMod::instance().applySettings();
}
} // namespace

bool registerMenu() {
    auto settings = UrdeMod::instance().config().snapshot();
    auto& self    = UrdeMod::instance().getSelf();

    std::string description =
        "Mobile URDE: extends entity/block entity render range and terrain detail range (experimental).\n"
        "Status: " + game::Runtime::instance().status();

    pl::modmenu::ModuleBuilder builder(kModuleId, "URDE Render Distance");
    builder.description(description)
        .modId(self.getId())
        .defaultEnabled(settings->enabled)
        .hideInHudEditor(true)
        .onToggle(onToggle)
        .onConfigChanged(onConfigChanged);

    builder.config("enabled", "Master switch", pl::modmenu::ConfigType::Toggle,
                   settings->enabled ? "true" : "false");
    builder.config("entity_range", "Entity render range (blocks)", pl::modmenu::ConfigType::SliderInt,
                   std::to_string(int(settings->entityRange)), "0", "512");
    builder.config("block_entity_range", "Block entity range (blocks)", pl::modmenu::ConfigType::SliderInt,
                   std::to_string(int(settings->blockEntityRange)), "0", "512");
    builder.config("terrain_detail", "Terrain detail range (blocks)", pl::modmenu::ConfigType::SliderInt,
                   std::to_string(int(settings->terrainDetail)), "0", "512");
    builder.config("particle_range", "Particle range (blocks)", pl::modmenu::ConfigType::SliderInt,
                   std::to_string(int(settings->particleRange)), "0", "512");
    builder.config("particle_capacity", "Manual particle capacity", pl::modmenu::ConfigType::SliderInt,
                   std::to_string(settings->particleCapacity), "0", "65536");
    builder.config("entity_shape", "Entity shape (circle currently acts as square)", pl::modmenu::ConfigType::Radio,
                   settings->squareShape ? "square" : "circle", "circle,square");
    builder.config("replication_margin", "Host replication margin", pl::modmenu::ConfigType::SliderInt,
                   std::to_string(int(settings->replicationMargin)), "0", "512");
    builder.config("update_interval", "Distant update interval (0 = native)", pl::modmenu::ConfigType::SliderInt,
                   std::to_string(int(settings->updateInterval)), "0", "10");

    bool ok = builder.registerModule();
    if (!ok) urde::log::error("Mod Menu module registration failed");
    return ok;
}

void unregisterMenu() { pl::modmenu::unregisterModule(kModuleId); }

} // namespace urde::ui
