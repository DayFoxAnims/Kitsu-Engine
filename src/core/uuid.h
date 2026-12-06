#pragma once

#include "core/types.h"

#include <functional>
#include <string>

namespace kitsu {

// 128-bit identifier, stable across serialization and (eventually) networking.
struct UUID {
    u64 high = 0;
    u64 low = 0;

    bool valid() const { return high != 0 || low != 0; }
    bool operator==(const UUID&) const = default;
};

struct UUIDHash {
    usize operator()(const UUID& id) const noexcept {
        const u64 hashHigh = std::hash<u64>{}(id.high);
        const u64 hashLow = std::hash<u64>{}(id.low);
        return (usize)(hashHigh ^
                       (hashLow + 0x9E3779B97F4A7C15ull + (hashHigh << 6) + (hashHigh >> 2)));
    }
};

UUID uuid_generate();
std::string uuid_to_string(const UUID& id);
UUID uuid_from_string(const std::string& str);

} // namespace kitsu
