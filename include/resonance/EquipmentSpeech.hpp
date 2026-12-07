#pragma once

#include "resonance/Localization.hpp"

#include <cctype>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace resonance {
// Visible state of a focused weapon, armor, accessory or ability candidate in
// the Equipment & Abilities picker.
struct EquipmentCandidate {
    // Row text without the native equipped mark, for example "Bronze Plate. x 2".
    std::string name;
    // The game paints its "E" mark on this row: the current member wears it.
    bool equipped_mark{};
    // The game paints another member's portrait on this row instead.
    bool owner_shown{};
    // That member's name when the native unit model resolves it.
    std::string owner;
};

// One stat the unit status window compares for the focused candidate.
struct EquipmentStatChange {
    std::string stat;
    int before{};
    int after{};
};

inline std::string equipment_candidate_label(const EquipmentCandidate& candidate) {
    if (candidate.name.empty()) return {};
    std::string prefix;
    if (candidate.equipped_mark) prefix = tr("Equipped");
    else if (candidate.owner_shown)
        prefix = trf("Equipped by {0}", {candidate.owner.empty() ? tr("another party member") : candidate.owner});
    return prefix.empty() ? candidate.name : prefix + ". " + candidate.name;
}

inline std::string equipment_stat_label(std::string_view label) {
    std::string abbreviation;
    for (unsigned char c : label) {
        if (c != ' ' && c != '.') abbreviation += static_cast<char>(std::tolower(c));
    }
    if (abbreviation == "atk") return tr("Attack");
    if (abbreviation == "mag") return tr("Magic");
    if (abbreviation == "def") return tr("Defense");
    if (abbreviation == "physatk") return tr("Physical Attack");
    if (abbreviation == "physdef") return tr("Physical Defense");
    if (abbreviation == "magatk") return tr("Magic Attack");
    if (abbreviation == "magdef") return tr("Magic Defense");
    return std::string(label);
}

inline std::string equipment_change_speech(const std::vector<EquipmentStatChange>& changes) {
    std::string result;
    for (const auto& change : changes) {
        if (change.stat.empty() || change.after == change.before) continue;
        const bool gain = change.after > change.before;
        const auto difference = static_cast<std::int64_t>(change.after) - change.before;
        const auto amount = std::to_string(gain ? difference : -difference);
        if (!result.empty()) result += ". ";
        result += trf(gain ? "{0} increases by {1}" : "{0} decreases by {1}",
            {equipment_stat_label(change.stat), amount});
    }
    return result;
}

// The whole number a native value text block shows. Digit grouping and
// surrounding spaces are ignored; any other character means the block does not
// show a plain number.
inline std::optional<int> displayed_number(std::string_view text) {
    long long value = 0;
    int digits = 0;
    bool negative = false;
    for (std::size_t at = 0; at < text.size(); ++at) {
        const char c = text[at];
        if (c >= '0' && c <= '9') {
            if (++digits > 9) return {};
            value = value * 10 + (c - '0');
        } else if (c == ' ' || c == ',' || c == '.' || c == '\'' || c == '+') {
            continue;
        } else if (static_cast<unsigned char>(c) == 0xc2 && at + 1 < text.size() &&
                   static_cast<unsigned char>(text[at + 1]) == 0xa0) {
            ++at;
        } else if (c == '-' && digits == 0 && !negative) {
            negative = true;
        } else if (static_cast<unsigned char>(c) == 0xe2 && at + 2 < text.size() &&
                   static_cast<unsigned char>(text[at + 1]) == 0x80 &&
                   (static_cast<unsigned char>(text[at + 2]) == 0x89 || static_cast<unsigned char>(text[at + 2]) == 0xaf)) {
            at += 2;  // thin or narrow no-break space used as a digit separator
        } else {
            return {};
        }
    }
    if (!digits) return {};
    return static_cast<int>(negative ? -value : value);
}
}
