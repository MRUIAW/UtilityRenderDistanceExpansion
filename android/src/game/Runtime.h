#pragma once

#include <memory>
#include <string>

#include "config/Settings.h"

namespace urde::game {

// Locates libminecraftpe.so, picks a calibrated profile and installs hooks.
// Safe to call when the library is not loaded yet: a small poller waits for it.
class Runtime {
public:
    static Runtime& instance();

    void start();
    void stop();
    void publish(std::shared_ptr<Settings const> settings);

    bool active() const;
    std::string status() const;

private:
    Runtime() = default;
    Runtime(Runtime const&) = delete;
    Runtime& operator=(Runtime const&) = delete;
    void threadMain();
};

} // namespace urde::game
