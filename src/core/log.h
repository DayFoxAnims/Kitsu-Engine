#pragma once

#include <cstddef>
#include <functional>
#include <string>

namespace kitsu::log {

enum class Level {
    Info = 0,
    Warn,
    Error,
};

struct Entry {
    Level level = Level::Info;
    std::string text;
};

using Sink = std::function<void(Level, const std::string&)>;

void set_sink(Sink sink);
void clear_sink();

void info(const char* fmt, ...);
void warn(const char* fmt, ...);
void error(const char* fmt, ...);

} // namespace kitsu::log
