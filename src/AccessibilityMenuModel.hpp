#pragma once

#include "resonance/AudioSettings.hpp"
#include "resonance/Localization.hpp"
#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace resonance::accessibility_menu_detail {
enum class Action { None, Open, Back, Decrease, Increase, Confirm };
struct Row {
    const char* label;
    int AudioSettings::*volume{};
    bool AudioSettings::*enabled{};
};
inline constexpr std::array rows{
    Row{"Beacon volume", &AudioSettings::beacon_volume},
    Row{"Beacon output"},
    Row{"Vibration strength", &AudioSettings::vibration_strength},
    Row{"Try directions"},
    Row{"Wall tones", nullptr, &AudioSettings::wall_enabled},
    Row{"Wall tone volume", &AudioSettings::wall_volume},
    Row{"NPC sounds", nullptr, &AudioSettings::npc_enabled},
    Row{"NPC sound volume", &AudioSettings::npc_volume},
    Row{"Object sounds", nullptr, &AudioSettings::object_enabled},
    Row{"Object sound volume", &AudioSettings::object_volume},
    Row{"Controller vibration", nullptr, &AudioSettings::haptics_enabled},
    Row{"Vibration strength", &AudioSettings::haptic_strength},
    Row{"PS5 fine haptics over USB", nullptr, &AudioSettings::haptic_fine},
    Row{"Vibrate with the beacon", nullptr, &AudioSettings::haptic_beacon},
    Row{"Vibrate for people and objects", nullptr, &AudioSettings::haptic_nearby},
    Row{"Vibrate for walls", nullptr, &AudioSettings::haptic_walls},
    Row{"Vibrate when the airship can land", nullptr, &AudioSettings::haptic_landing},
    Row{"Vibrate on your battle turns", nullptr, &AudioSettings::haptic_battle},
    Row{"Feel each vibration"},
    Row{"Repeat Resonance and Limit Burst Descriptions", nullptr, &AudioSettings::repeat_battle_skill_descriptions},
    Row{"Reset Battle Descriptions"},
};
inline constexpr auto battle_reset_index = static_cast<int>(rows.size()) - 1;
inline constexpr int output_index = 1, strength_index = 2, practice_index = 3;
inline constexpr std::array directions{"up","up-right","right","down-right","down","down-left","left","up-left"};
// oni32 (TheBlindOni): the vibration glossary, felt one at a time (PS5 fine haptics, or rumble).
inline constexpr int sampler_index = 18;
static_assert(std::string_view(rows[sampler_index].label) == "Feel each vibration");
inline constexpr std::array samples{
    "Guide, target close ahead","Guide, target far to the left","Guide, target behind you","Arrived",
    "Guidance stopped early","Drifting off the guide's line","A person nearby","A Tablet Shard nearby",
    "A chest nearby","An item on the ground nearby","A save point nearby","A ladder nearby","A door nearby",
    "A Magic Pot nearby","Something else to use nearby","Bumping a wall","The airship can land",
    "Your battle turn","Entering a grind spot","Leaving a grind spot","Tablet Shard picked up","You obtained something"};

inline bool confirm_battle_reset(std::string& armed_save, bool selected,
                                 std::string_view current_save, Action action) {
    if (!selected || current_save != armed_save) armed_save.clear();
    if (!selected || current_save.empty() || action != Action::Confirm) return false;
    if (armed_save.empty()) {
        armed_save = current_save;
        return false;
    }
    armed_save.clear();
    return true;
}

template<class Tag>
std::optional<std::vector<Tag>> insert_menu_entry(std::span<const Tag> original, Tag options) {
    const auto where = std::find(original.begin(), original.end(), options);
    if (where == original.end() || options == Tag{} ||
        std::find(where + 1, original.end(), options) != original.end() ||
        std::find(original.begin(), original.end(), Tag{}) != original.end()) return {};
    std::vector<Tag> result(original.begin(), original.end());
    result.insert(result.begin() + (where - original.begin()) + 1, Tag{});
    return result;
}

inline std::string value(const AudioSettings& settings, int index, bool spoken = true, int direction = 0) {
    if (index < 0 || index >= static_cast<int>(rows.size())) return {};
    if (index == output_index)
        return tr(settings.beacon_output == BeaconOutput::Audio ? "Audio" :
            settings.beacon_output == BeaconOutput::Vibration ? "Vibration" : "Both");
    if (index == practice_index) {
        const auto name = tr(directions.at(direction));
        return spoken ? trf("{0}. Left or right to choose. Confirm to vibrate.", {name}) : name;
    }
    if (index == sampler_index) {
        const auto name = tr(samples.at(std::clamp(direction, 0, static_cast<int>(samples.size()) - 1)));
        return spoken ? trf("{0}. Left or right to choose. Confirm to feel it.", {name}) : name;
    }
    const auto& row = rows[index];
    if (row.volume)
        return trf(spoken ? "{0} percent" : "{0}%", {std::to_string(settings.*row.volume)});
    if (!row.enabled) return tr("Press Confirm");
    return tr(settings.*row.enabled ? "On" : "Off");
}

inline bool adjust(AudioSettings& settings, int index, Action action) {
    if (index < 0 || index >= static_cast<int>(rows.size())) return false;
    if (index == output_index) {
        if (action != Action::Decrease && action != Action::Increase && action != Action::Confirm) return false;
        settings.beacon_output = static_cast<BeaconOutput>(
            (static_cast<int>(settings.beacon_output) + (action == Action::Decrease ? 2 : 1)) % 3);
        return true;
    }
    const auto& row = rows[index];
    if (row.volume) {
        if (action != Action::Decrease && action != Action::Increase) return false;
        auto& volume = settings.*row.volume;
        const auto previous = volume;
        volume = std::clamp(volume + (action == Action::Increase ? 10 : -10), 0, 100);
        return previous != volume;
    }
    if (!row.enabled) return false;
    auto& enabled = settings.*row.enabled;
    const auto previous = enabled;
    if (action == Action::Confirm) enabled = !enabled;
    if (action == Action::Increase) enabled = true;
    if (action == Action::Decrease) enabled = false;
    return previous != enabled;
}
}
