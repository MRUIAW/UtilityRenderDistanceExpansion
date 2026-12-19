#pragma once

#include <fmt/format.h>
#include <pl/Logger.hpp>

#include <filesystem>
#include <string>

namespace urde::log {

// Initializes the per-session log file. Logs also always go to Android logcat
// with the "URDE" tag. Safe to call once at mod load.
void init(std::filesystem::path const& logDirectory);

// Absolute path of the current session log (empty before init()).
std::string path();

// Implemented in Log.cpp; appends one line to the session file.
void detail_write(char level, std::string const& message);

template <typename... Args>
void info(fmt::format_string<Args...> format, Args&&... args) {
    std::string message = fmt::format(format, std::forward<Args>(args)...);
    pl::log::Logger::getOrCreate("URDE").info("{}", message);
    detail_write('I', message);
}

template <typename... Args>
void warn(fmt::format_string<Args...> format, Args&&... args) {
    std::string message = fmt::format(format, std::forward<Args>(args)...);
    pl::log::Logger::getOrCreate("URDE").warn("{}", message);
    detail_write('W', message);
}

template <typename... Args>
void error(fmt::format_string<Args...> format, Args&&... args) {
    std::string message = fmt::format(format, std::forward<Args>(args)...);
    pl::log::Logger::getOrCreate("URDE").error("{}", message);
    detail_write('E', message);
}

} // namespace urde::log
