#pragma once
#include "resonance/AudioSettings.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace resonance {
struct BeaconChannels {
    bool audio{},vibration{};
    bool any() const {return audio||vibration;}
    bool operator==(const BeaconChannels&) const=default;
};
inline BeaconChannels beacon_channels(const AudioSettings& settings,bool audio_ready,bool pad_ready) {
    return {settings.beacon_output!=BeaconOutput::Vibration&&settings.beacon_volume>0&&audio_ready,
            settings.beacon_output!=BeaconOutput::Audio&&settings.vibration_strength>0&&pad_ready};
}

// Clockwise from stick up. Keep the previous sector for another four degrees
// near a boundary, so small changes in the path don't alternate grips.
inline int beacon_direction(double azimuth,int previous=-1) {
    if(previous>=0&&std::abs(std::remainder(azimuth-previous*45.,360.))<26.5)return previous;
    return (static_cast<int>(std::lround(std::remainder(azimuth,360.)/45.))+8)%8;
}
struct MotorLevels {std::uint16_t left{},right{};};
struct BeaconPattern {
    MotorLevels motors;
    unsigned duration_ms;
    bool pair;
    bool on(std::int64_t elapsed_ms) const {
        return elapsed_ms>=0&&(elapsed_ms<duration_ms||(pair&&elapsed_ms>=180&&elapsed_ms<270));
    }
};
inline BeaconPattern beacon_pattern(int direction,int strength) {
    const auto speed=static_cast<std::uint16_t>((std::clamp(strength,0,100)*65535+50)/100);
    const bool horizontal=direction==2||direction==6;
    return {{direction>0&&direction<4?std::uint16_t{}:speed,direction>4?std::uint16_t{}:speed},
            horizontal?220u:90u,direction>=3&&direction<=5};
}
inline unsigned haptic_interval_ms(double remaining_metres,bool mog_tag=false) {
    const auto metres=std::max(0.,remaining_metres);
    // Leave a gap after even the 270 ms double tap during a chase.
    const auto fraction=metres/(metres+6);
    return (mog_tag?400u:500u)+static_cast<unsigned>(std::lround((mog_tag?220:700)*fraction));
}
}
