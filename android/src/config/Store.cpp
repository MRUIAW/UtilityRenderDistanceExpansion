#include "config/Store.h"

#include <fstream>
#include <stdexcept>

namespace urde {

void ConfigStore::load(std::filesystem::path const& file) {
    std::lock_guard lock(mMutex);
    mPath = file;
    std::error_code ec;
    std::filesystem::create_directories(mPath.parent_path(), ec);

    if (!std::filesystem::exists(mPath)) {
        std::string ignored;
        persist(*mSnapshot, ignored);
        return;
    }

    try {
        std::ifstream stream(mPath);
        if (!stream) throw std::runtime_error("cannot open config");
        nlohmann::json json;
        stream >> json;
        mSnapshot = std::make_shared<Settings const>(Settings::decode(json));
    } catch (std::exception const&) {
        // Invalid file: keep defaults, do not overwrite the user's file here.
        mSnapshot = std::make_shared<Settings const>();
    }
}

bool ConfigStore::persist(Settings const& value, std::string& error) const {
    try {
        std::error_code ec;
        std::filesystem::create_directories(mPath.parent_path(), ec);
        auto temp = mPath;
        temp += ".tmp";
        {
            std::ofstream stream(temp, std::ios::trunc);
            stream.exceptions(std::ios::badbit | std::ios::failbit);
            stream << value.encode().dump(4) << '\n';
        }
        std::filesystem::rename(temp, mPath, ec);
        if (ec) {
            std::filesystem::remove(mPath, ec);
            ec.clear();
            std::filesystem::rename(temp, mPath, ec);
            if (ec) throw std::runtime_error("cannot replace config: " + ec.message());
        }
        return true;
    } catch (std::exception const& e) {
        error = e.what();
        return false;
    }
}

bool ConfigStore::change(std::string const& key, std::string const& value, std::string& error) {
    std::lock_guard lock(mMutex);
    Settings next = *mSnapshot;
    if (!next.setFromText(key, value, error)) return false;
    if (!persist(next, error)) return false;
    mSnapshot = std::make_shared<Settings const>(next);
    return true;
}

bool ConfigStore::apply(Settings next, std::string& error) {
    std::lock_guard lock(mMutex);
    try {
        next.validate();
    } catch (std::exception const& e) {
        error = e.what();
        return false;
    }
    if (!persist(next, error)) return false;
    mSnapshot = std::make_shared<Settings const>(next);
    return true;
}

std::shared_ptr<Settings const> ConfigStore::snapshot() const {
    std::lock_guard lock(mMutex);
    return mSnapshot;
}

} // namespace urde
