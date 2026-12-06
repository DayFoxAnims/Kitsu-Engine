#include "core/uuid.h"

#include <chrono>
#include <cstdio>

namespace kitsu {
namespace {

u64 next_random(u64& state) {
    state += 0x9E3779B97F4A7C15ull;
    u64 z = state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

u64 make_seed() {
    const u64 time =
        (u64)std::chrono::high_resolution_clock::now().time_since_epoch().count();
    static u64 counter = 0;
    ++counter;
    return time ^ (counter * 0x9E3779B97F4A7C15ull) ^ (u64)(std::uintptr_t)&counter;
}

} // namespace

UUID uuid_generate() {
    static u64 state = make_seed();

    u64 high = next_random(state);
    u64 low = next_random(state);

    // RFC 4122 version 4 (random) and variant bits.
    high = (high & 0xFFFFFFFFFFFF0FFFull) | 0x0000000000004000ull;
    low = (low & 0x3FFFFFFFFFFFFFFFull) | 0x8000000000000000ull;

    return UUID{high, low};
}

std::string uuid_to_string(const UUID& id) {
    char buffer[37];
    std::snprintf(buffer,
                  sizeof(buffer),
                  "%08x-%04x-%04x-%04x-%012llx",
                  (unsigned)(id.high >> 32),
                  (unsigned)((id.high >> 16) & 0xFFFFu),
                  (unsigned)(id.high & 0xFFFFu),
                  (unsigned)((id.low >> 48) & 0xFFFFu),
                  (unsigned long long)(id.low & 0xFFFFFFFFFFFFull));
    return std::string(buffer);
}

UUID uuid_from_string(const std::string& str) {
    unsigned a = 0, b = 0, c = 0, d = 0;
    unsigned long long e = 0;
    if (std::sscanf(str.c_str(), "%8x-%4x-%4x-%4x-%12llx", &a, &b, &c, &d, &e) != 5) {
        return {};
    }
    UUID id;
    id.high = ((u64)a << 32) | ((u64)b << 16) | (u64)c;
    id.low = ((u64)d << 48) | (u64)e;
    return id;
}

} // namespace kitsu
