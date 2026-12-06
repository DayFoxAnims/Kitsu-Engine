#include "core/log.h"

#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <vector>

namespace kitsu::log {
namespace {

std::mutex g_sinkMutex;
Sink g_sink;

std::string vformat(const char* fmt, std::va_list args) {
    va_list argsCopy;
    va_copy(argsCopy, args);
    const int needed = std::vsnprintf(nullptr, 0, fmt, argsCopy);
    va_end(argsCopy);
    if (needed <= 0) return {};

    std::string out;
    out.resize((size_t)needed);
    std::vsnprintf(out.data(), out.size() + 1, fmt, args);
    return out;
}

void emit(Level level, const char* prefix, const char* fmt, std::va_list args) {
    std::string msg = vformat(fmt, args);

    std::fputs(prefix, stderr);
    std::fputs(msg.c_str(), stderr);
    std::fputc('\n', stderr);
    std::fflush(stderr);

    Sink sinkCopy;
    {
        std::lock_guard<std::mutex> lock(g_sinkMutex);
        sinkCopy = g_sink;
    }
    if (sinkCopy) {
        sinkCopy(level, msg);
    }
}

} // namespace

void set_sink(Sink sink) {
    std::lock_guard<std::mutex> lock(g_sinkMutex);
    g_sink = std::move(sink);
}

void clear_sink() {
    std::lock_guard<std::mutex> lock(g_sinkMutex);
    g_sink = {};
}

void info(const char* fmt, ...) {
    std::va_list args;
    va_start(args, fmt);
    emit(Level::Info, "[info ] ", fmt, args);
    va_end(args);
}

void warn(const char* fmt, ...) {
    std::va_list args;
    va_start(args, fmt);
    emit(Level::Warn, "[warn ] ", fmt, args);
    va_end(args);
}

void error(const char* fmt, ...) {
    std::va_list args;
    va_start(args, fmt);
    emit(Level::Error, "[error] ", fmt, args);
    va_end(args);
}

} // namespace kitsu::log
