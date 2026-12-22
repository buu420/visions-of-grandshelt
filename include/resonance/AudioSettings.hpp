#pragma once
#include <cstdint>
#include <filesystem>

namespace resonance {
enum class BeaconOutput { Audio, Vibration, Both };
struct AudioSettings {
    int beacon_volume=100;
    int wall_volume=100;
    int npc_volume=100;
    int object_volume=100;
    bool wall_enabled=true;
    bool npc_enabled=true;
    bool object_enabled=true;
    bool repeat_battle_skill_descriptions=false;
    BeaconOutput beacon_output=BeaconOutput::Audio;
    int vibration_strength=60;
    // TheBlindOni (oni17): controller vibration.
    bool haptics_enabled=true;
    int haptic_strength=70;
    bool haptic_fine=true;      // PS5 DualSense over USB: felt tones through its motors instead of rumble
    bool haptic_beacon=true;
    bool haptic_nearby=true;
    bool haptic_walls=true;
    bool haptic_landing=true;
    bool haptic_battle=true;
    bool operator==(const AudioSettings&) const=default;
};

AudioSettings load_audio_settings(const std::filesystem::path& path);
bool save_audio_settings(const std::filesystem::path& path,const AudioSettings& settings);
double audio_gain(int percent,bool enabled=true) noexcept;
std::int16_t scale_audio_sample(std::int16_t sample,int percent) noexcept;
}
