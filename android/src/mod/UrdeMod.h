#pragma once

#include <pl/Mod.hpp>

#include "config/Store.h"

namespace urde {

class UrdeMod {
public:
    static UrdeMod& instance();

    UrdeMod();

    [[nodiscard]] ll::mod::NativeMod& getSelf() const { return mSelf; }
    [[nodiscard]] ConfigStore&         config() { return mConfig; }

    bool load();
    bool enable();
    bool disable();
    bool unload();

    void applySettings();

private:
    ll::mod::NativeMod& mSelf;
    ConfigStore         mConfig;
    void*               mSelfHandle = nullptr; // keeps this library mapped
};

} // namespace urde
