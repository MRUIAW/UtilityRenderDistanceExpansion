#include "util/Log.h"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <mutex>

namespace urde::log {
namespace {
std::mutex          gMutex;
std::ofstream       gFile;
std::string         gPath;

std::string timestamp() {
    using namespace std::chrono;
    auto now = system_clock::now();
    auto ms  = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    std::time_t seconds = system_clock::to_time_t(now);
    std::tm     local{};
    localtime_r(&seconds, &local);
    char buffer[32]{};
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d:%02d.%03d", local.tm_hour, local.tm_min, local.tm_sec,
                  static_cast<int>(ms.count()));
    return buffer;
}
} // namespace

void init(std::filesystem::path const& logDirectory) {
    std::lock_guard lock(gMutex);
    std::error_code ec;
    std::filesystem::create_directories(logDirectory, ec);

    auto file = logDirectory / "urde.log";
    if (std::filesystem::exists(file, ec) && std::filesystem::file_size(file, ec) > 512 * 1024) {
        auto previous = logDirectory / "urde.prev.log";
        std::filesystem::remove(previous, ec);
        std::filesystem::rename(file, previous, ec);
    }

    gPath = file.string();
    gFile.open(file, std::ios::out | std::ios::trunc);
    if (gFile) {
        gFile << "URDE mobile log " << timestamp() << "\n";
        gFile.flush();
    }
}

std::string path() {
    std::lock_guard lock(gMutex);
    return gPath;
}

void detail_write(char level, std::string const& message) {
    std::lock_guard lock(gMutex);
    if (!gFile) return;
    gFile << timestamp() << ' ' << level << ' ' << message << '\n';
    gFile.flush();
}

} // namespace urde::log
