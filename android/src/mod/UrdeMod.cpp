#include "mod/UrdeMod.h"

#include <dlfcn.h>

#include <filesystem>

#include "game/Runtime.h"
#include "ui/Menu.h"
#include "util/Log.h"

namespace urde {

UrdeMod& UrdeMod::instance() {
    static UrdeMod instance;
    return instance;
}

UrdeMod::UrdeMod() : mSelf(*ll::mod::NativeMod::current()) {}

bool UrdeMod::load() {
    auto& self = getSelf();

    urde::log::init(self.getModDir() / "logs");
    urde::log::info("URDE mobile {} loading; mod_dir={}", self.getVersion(), self.getModDir().string());
    urde::log::info("log file: {}", urde::log::path());

    // Keep this library mapped for the whole process lifetime. Hooks installed
    // into libminecraftpe.so point back into this .so; if the launcher later
    // dlcloses us, those callbacks would jump into unmapped memory.
    mSelfHandle = dlopen(self.getLibraryPath().c_str(), RTLD_NOW | RTLD_NOLOAD);

    std::error_code ec;
    std::filesystem::create_directories(self.getConfigDir(), ec);
    if (ec) {
        urde::log::error("cannot create config dir {}: {}", self.getConfigDir().string(), ec.message());
        return false;
    }
    mConfig.load(self.getConfigDir() / "config.json");
    auto settings = mConfig.snapshot();
    urde::log::info(
        "config: entity_range={} block_entity_range={} terrain_detail={} margin={} shape={} interval={} enabled={}",
        settings->entityRange, settings->blockEntityRange, settings->terrainDetail, settings->replicationMargin,
        settings->squareShape ? "square" : "circle", settings->updateInterval, settings->enabled);
    return true;
}

bool UrdeMod::enable() {
    applySettings();
    ui::registerMenu();
    game::Runtime::instance().start();
    urde::log::info("enabled; {}", game::Runtime::instance().status());
    return true;
}

bool UrdeMod::disable() {
    // Hooks stay installed but become pass-through; this avoids unhooking while
    // the render thread may be inside a detour. Re-enable restores the snapshot.
    game::Runtime::instance().publish(nullptr);
    ui::unregisterMenu();
    urde::log::info("disabled (hooks pass through)");
    return true;
}

bool UrdeMod::unload() {
    game::Runtime::instance().publish(nullptr);
    ui::unregisterMenu();
    return true;
}

void UrdeMod::applySettings() { game::Runtime::instance().publish(mConfig.snapshot()); }

} // namespace urde
