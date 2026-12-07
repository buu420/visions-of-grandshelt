#pragma once

#include "resonance/Core.hpp"
#include "resonance/UnrealApi.hpp"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace resonance {
// Widget-tree services the reader lends to the equipment adapter. Both follow
// the reader's presentation rules: hidden widgets, inactive switcher pages and
// pooled list rows are never visited or read.
struct EquipmentReader {
    // Visible text below root, omitting the subtree rooted at skip.
    std::function<std::string(unreal::UObject* root, unreal::UObject* skip)> text;
    // Visits every presented widget below root, including generated list rows.
    std::function<void(unreal::UObject* root, const std::function<void(unreal::UObject*)>&)> walk;
};

// The caller passes the active Equipment & Abilities scene and the visible
// native selection already obtained for the current input target.
std::optional<MenuSnapshot> equipment_row_snapshot(unreal::UObject* scene, unreal::UObject* menu,
    unreal::UObject* focused, int index, int count, std::string_view displayed, const EquipmentReader& reader);

// Stat changes the unit status window shows while the focused weapon, armor or
// accessory candidate is compared. An empty string means the window compares
// nothing for this row. No value means the window still shows the previous
// candidate, so the caller should wait for the next frame.
std::optional<std::string> equipment_comparison(unreal::UObject* scene, unreal::UObject* focused,
    const EquipmentReader& reader);
}
