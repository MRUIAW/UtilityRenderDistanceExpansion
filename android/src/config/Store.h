#pragma once

#include <filesystem>
#include <memory>
#include <mutex>
#include <string>

#include "config/Settings.h"

namespace urde {

// Owns config/config.json. Every accepted change is persisted first and then
// published as an immutable snapshot; readers take the mutex briefly.
class ConfigStore {
public:
    void load(std::filesystem::path const& file);
    bool change(std::string const& key, std::string const& value, std::string& error);
    bool apply(Settings next, std::string& error);

    std::shared_ptr<Settings const> snapshot() const;
    std::filesystem::path const&    path() const { return mPath; }

private:
    bool persist(Settings const& value, std::string& error) const;
    std::filesystem::path            mPath;
    mutable std::mutex               mMutex;
    std::shared_ptr<Settings const>  mSnapshot{std::make_shared<Settings const>()};
};

} // namespace urde
