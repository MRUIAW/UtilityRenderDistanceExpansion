#include "game/Runtime.h"

#include "util/Log.h"

#include <dlfcn.h>

#include <atomic>
#include <chrono>
#include <string>
#include <thread>

#include <pl/memory/Signature.hpp>

#include "game/Profile.h"
#include "hooks/ClientRange.h"
#include "hooks/ReplicationDiag.h"


namespace urde::game {
namespace {
bool libraryLoaded() {
    void* handle = dlopen("libminecraftpe.so", RTLD_NOW | RTLD_NOLOAD);
    if (!handle) return false;
    dlclose(handle);
    return true;
}
} // namespace

Runtime& Runtime::instance() {
    static Runtime runtime;
    return runtime;
}

void Runtime::publish(std::shared_ptr<Settings const> settings) { hooks::publishSettings(std::move(settings)); }

bool Runtime::active() const { return hooks::clientRangeInstalled(); }

std::string Runtime::status() const {
    if (hooks::clientRangeInstalled()) return "active";
    return "inert (waiting for a calibrated game profile)";
}

void Runtime::start() {
    static std::atomic<bool> started{false};
    if (started.exchange(true)) return;
    std::thread([this] {
        threadMain();
        started.store(false);
    }).detach();
}

void Runtime::stop() {
    // Hooks are process-wide and stay installed while the game is running; the
    // mod disables ranges through the settings snapshot instead of unhooking
    // from an arbitrary thread. Unhook only happens at process end.
}

void Runtime::threadMain() {
    if (!libraryLoaded()) {
        urde::log::info("waiting for libminecraftpe.so ...");
    }
    for (int i = 0; i < 2400; ++i) { // up to ~10 minutes
        if (libraryLoaded()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    if (!libraryLoaded()) {
        urde::log::warn("libminecraftpe.so never appeared; URDE stays inert");
        return;
    }
    urde::log::info("libminecraftpe.so loaded; resolving URDE profile");

    size_t            count = 0;
    Profile const*    list  = profiles(count);
    for (size_t i = 0; i < count; ++i) {
        Profile const& profile = list[i];
        if (!profile.anchorAob) {
            urde::log::warn("profile '{}' has no version anchor; skipped", profile.name);
            continue;
        }
        uintptr_t anchor = pl::memory::resolveSignature(profile.anchorAob, "libminecraftpe.so");
        urde::log::info("profile '{}' anchor=0x{:x}", profile.name, anchor);
        if (!anchor) continue;
        if (!profile.entityRangeReady()) {
            urde::log::warn("profile '{}' anchor matched but locators are incomplete", profile.name);
            continue;
        }

        bool const client      = hooks::installClientRange(profile);
        bool const replication = hooks::installReplicationHooks(profile);
        if (client || replication) {
            urde::log::info("URDE profile '{}' active (client={} replication={})", profile.name, client, replication);
            return;
        }
    }
    urde::log::warn("no calibrated profile matched this game build ({} known); features stay off", count);
}

} // namespace urde::game
