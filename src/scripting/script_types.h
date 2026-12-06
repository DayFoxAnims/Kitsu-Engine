#pragma once

#include "core/types.h"

#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace kitsu {

enum class ScriptFieldType : u8 {
    Bool = 0, Int, Float, String, Vec2, Vec3, Vec4, Color, Enum, Asset, Entity, Array, Object, Group
};

struct ScriptFieldValue;
struct ScriptFieldDef;
struct ScriptObjectField;
using ScriptArray = std::vector<ScriptFieldValue>;
using ScriptObject = std::vector<ScriptObjectField>;

struct ScriptFieldValue {
    ScriptFieldType type = ScriptFieldType::Float;
    std::variant<bool, i64, double, std::string, Vec2, Vec3, Vec4,
                 std::shared_ptr<ScriptArray>, std::shared_ptr<ScriptObject>> data = 0.0;
    std::string enumValue;
    std::string assetKind;
    bool operator==(const ScriptFieldValue& o) const {
        return type == o.type && data == o.data && enumValue == o.enumValue && assetKind == o.assetKind;
    }
};

struct ScriptObjectField {
    std::string key;
    ScriptFieldValue value;
    bool operator==(const ScriptObjectField& o) const { return key == o.key && value == o.value; }
};

struct ScriptFieldDef {
    std::string key;
    std::string name;
    ScriptFieldType type = ScriptFieldType::Float;
    ScriptFieldValue defaultValue;
    std::string tooltip;
    float min = 0, max = 0, step = 0;
    bool hasMin = false, hasMax = false, hasStep = false;
    std::vector<std::string> enumOptions;
    std::string assetKind;
    std::shared_ptr<ScriptFieldDef> itemDef; // for arrays
    std::vector<ScriptFieldDef> children; // for object/group
    bool isGroup = false;
};

inline ScriptArray& script_array(ScriptFieldValue& v) {
    if (!std::holds_alternative<std::shared_ptr<ScriptArray>>(v.data) || !std::get<std::shared_ptr<ScriptArray>>(v.data))
        v.data = std::make_shared<ScriptArray>();
    return *std::get<std::shared_ptr<ScriptArray>>(v.data);
}
inline const ScriptArray& script_array(const ScriptFieldValue& v) {
    static ScriptArray empty;
    if (!std::holds_alternative<std::shared_ptr<ScriptArray>>(v.data) || !std::get<std::shared_ptr<ScriptArray>>(v.data)) return empty;
    return *std::get<std::shared_ptr<ScriptArray>>(v.data);
}
inline ScriptObject& script_object(ScriptFieldValue& v) {
    if (!std::holds_alternative<std::shared_ptr<ScriptObject>>(v.data) || !std::get<std::shared_ptr<ScriptObject>>(v.data))
        v.data = std::make_shared<ScriptObject>();
    return *std::get<std::shared_ptr<ScriptObject>>(v.data);
}
inline const ScriptObject& script_object(const ScriptFieldValue& v) {
    static ScriptObject empty;
    if (!std::holds_alternative<std::shared_ptr<ScriptObject>>(v.data) || !std::get<std::shared_ptr<ScriptObject>>(v.data)) return empty;
    return *std::get<std::shared_ptr<ScriptObject>>(v.data);
}

} // namespace kitsu
