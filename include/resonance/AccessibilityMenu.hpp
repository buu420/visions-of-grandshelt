#pragma once
#include <utility>

#include "resonance/AudioSettings.hpp"
#include "resonance/Core.hpp"
#include "resonance/UnrealApi.hpp"
#include <functional>

namespace resonance {
namespace accessibility_menu_detail { enum class Action; }
class AccessibilityMenu {
public:
    void tick(unreal::UObject* active, AudioSettings& settings, std::string_view save,
              const std::function<bool(std::string_view)>& reset_battle_descriptions);
    bool before_event(unreal::UObject*, unreal::UFunction*, void* params);
    bool open() const { return open_; }
    bool practicing() const { return practicing_; }
    const std::optional<int>& preview() const { return preview_; }
    std::string direction_name() const;
    // oni32: the glossary entry to feel, once, after Confirm on "Feel each vibration".
    std::optional<int> take_sample() { return std::exchange(sample_request_, std::nullopt); }
    const std::optional<MenuSnapshot>& snapshot() const { return snapshot_; }

private:
    unreal::UObject* root_{};
    unreal::UObject* layout_{};
    unreal::UObject* widget_{};
    unreal::UObject* menu_{};
    unreal::UObject* title_{};
    unreal::UObject* entry_{};
    std::optional<MenuSnapshot> snapshot_;
    std::optional<bool> battle_reset_result_;
    std::string armed_reset_save_;
    accessibility_menu_detail::Action request_{};
    int request_index_{-1};
    int direction_{};
    int sample_{};
    std::optional<int> sample_request_;
    std::optional<int> preview_;
    bool practicing_{};
    bool open_{};
    bool updating_{};
    bool title_changed_{};
    bool rebuild_failed_{};
    bool unavailable_logged_{};
    bool added_logged_{};
};
}
