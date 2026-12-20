#include "resonance/AudioSettings.hpp"
#include "AtomicTextFile.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>

namespace resonance {
namespace {
constexpr std::array volume_fields{
    std::pair{"beacon_volume",&AudioSettings::beacon_volume},
    std::pair{"vibration_strength",&AudioSettings::vibration_strength},
    std::pair{"wall_volume",&AudioSettings::wall_volume},
    std::pair{"npc_volume",&AudioSettings::npc_volume},
    std::pair{"object_volume",&AudioSettings::object_volume},
    std::pair{"haptic_strength",&AudioSettings::haptic_strength},
};
constexpr std::array toggle_fields{
    std::pair{"wall_enabled",&AudioSettings::wall_enabled},
    std::pair{"npc_enabled",&AudioSettings::npc_enabled},
    std::pair{"object_enabled",&AudioSettings::object_enabled},
    std::pair{"repeat_battle_skill_descriptions",&AudioSettings::repeat_battle_skill_descriptions},
    std::pair{"haptics_enabled",&AudioSettings::haptics_enabled},
    std::pair{"haptic_fine",&AudioSettings::haptic_fine},
    std::pair{"haptic_beacon",&AudioSettings::haptic_beacon},
    std::pair{"haptic_nearby",&AudioSettings::haptic_nearby},
    std::pair{"haptic_walls",&AudioSettings::haptic_walls},
    std::pair{"haptic_landing",&AudioSettings::haptic_landing},
    std::pair{"haptic_battle",&AudioSettings::haptic_battle},
};

constexpr int bounded_volume(int percent) noexcept {return std::clamp(percent,0,100);}

std::string_view trim(std::string_view text) {
    constexpr auto whitespace=" \t\r";
    const auto start=text.find_first_not_of(whitespace);
    if(start==std::string_view::npos)return {};
    return text.substr(start,text.find_last_not_of(whitespace)-start+1);
}

void apply_setting(AudioSettings& settings,std::string_view key,std::string_view value) {
    if(value.empty())return;
    if(key=="beacon_output") {
        if(value=="audio")settings.beacon_output=BeaconOutput::Audio;
        else if(value=="vibration")settings.beacon_output=BeaconOutput::Vibration;
        else if(value=="both")settings.beacon_output=BeaconOutput::Both;
        return;
    }
    for(const auto& [name,member]:volume_fields) {
        if(name!=key)continue;
        int percent{};
        const auto end=value.data()+value.size();
        const auto result=std::from_chars(value.data(),end,percent);
        if(result.ec==std::errc{}&&result.ptr==end)settings.*member=bounded_volume(percent);
        return;
    }
    for(const auto& [name,member]:toggle_fields) {
        if(name!=key)continue;
        if(value=="1"||value=="true")settings.*member=true;
        else if(value=="0"||value=="false")settings.*member=false;
        return;
    }
}

}

AudioSettings load_audio_settings(const std::filesystem::path& path) {
    AudioSettings settings;
    std::ifstream file(path,std::ios::binary);
    for(std::string line;std::getline(file,line);) {
        const auto separator=line.find('=');
        if(separator==std::string::npos)continue;
        const std::string_view text=line;
        apply_setting(settings,trim(text.substr(0,separator)),trim(text.substr(separator+1)));
    }
    return settings;
}

bool save_audio_settings(const std::filesystem::path& path,const AudioSettings& settings) {
    std::string text="beacon_output=";
    text+=settings.beacon_output==BeaconOutput::Vibration?"vibration\n":
        settings.beacon_output==BeaconOutput::Both?"both\n":"audio\n";
    for(const auto& [name,member]:volume_fields)
        text += std::string(name) + '=' + std::to_string(bounded_volume(settings.*member)) + '\n';
    for(const auto& [name,member]:toggle_fields)
        text += std::string(name) + '=' + (settings.*member ? '1' : '0') + '\n';
    return write_atomic_text(path, text);
}

double audio_gain(int percent,bool enabled) noexcept {
    return enabled?bounded_volume(percent)/100.:0.;
}

std::int16_t scale_audio_sample(std::int16_t sample,int percent) noexcept {
    const int scaled=sample*bounded_volume(percent);
    return static_cast<std::int16_t>((scaled+(scaled<0?-50:50))/100);
}
}
