#pragma once
#include "resonance/Navigation.hpp"
#include <cmath>
#include <cstdint>
#include <string_view>

namespace resonance::unreal { class UObject; }

namespace resonance {
enum class NativeWalkingInstall { Ready, Retryable, Unavailable };
enum class NativeGroundTravel : std::uint8_t { Walking=1, Chocobo=3, SuniooIce };

// Sunioo uses MOVE_Flying for the player on the frozen pond. The player
// stays on the ice at a foot height near -130 cm, even at rest. Keep the
// exception local to that surface, including its shallow edges.
constexpr bool sunioo_ice_height(double feet_z) {
    return feet_z>=-160.&&feet_z<=-100.;
}
constexpr bool sunioo_ice_surface(std::wstring_view world,bool player,double feet_z) {
    return player&&world==L"/Game/Map/Town/07Mys/07Mys_20/Town_07Mys_20_PL.Town_07Mys_20_PL"&&
           sunioo_ice_height(feet_z);
}

// The ice handler can carry entry velocity until its glide timer expires.
// Keep the beacon active throughout, but wait before supplying any input.
inline bool sunioo_ice_steerable(unsigned sliding,unsigned surface,float elapsed,float duration) {
    return sliding==1&&surface==17&&std::isfinite(elapsed)&&duration>0.f&&elapsed>=duration;
}

// On the shore, the ice handler dispatches straight back to walking.
constexpr bool sunioo_shore_walk(bool shore,unsigned sliding,unsigned surface) {
    return shore&&sliding==1&&surface==19;
}

// The mounted chocobo reports movement method 3. With the deluxe Magitek Armor
// Key appearance it is a BP_MapUnitMagicAromor_Field (a CPP_MapUnit_Chocobo
// subclass) reporting method 5 (measured 2026-11-28 on the world map).
constexpr bool chocobo_travel_method(unsigned method) {
    return method==3||method==5;
}
constexpr std::optional<NativeGroundTravel> native_ground_travel(unsigned method,unsigned movement_mode,bool chocobo,
                                                                bool sunioo_ice=false) {
    if(sunioo_ice&&movement_mode==5&&method==1&&!chocobo)return NativeGroundTravel::SuniooIce;
    if(movement_mode!=1)return {};
    if(method==1&&!chocobo)return NativeGroundTravel::Walking;
    if(chocobo_travel_method(method)&&chocobo)return NativeGroundTravel::Chocobo;
    return {};
}
constexpr bool native_walking_gain_valid(NativeGroundTravel travel,float gain) {
    // The same native tick multiplies the mounted gait gain by ten.
    if(travel==NativeGroundTravel::Chocobo)return gain==8.f||gain==16.f;
    return gain>0.f&&gain<=1.6f;
}

// Retry a temporary startup failure only on a fresh walking request.
class NativeWalkingStartup {
public:
    bool due(std::uint64_t now, bool requested) const {
        if (attempts_ == 0) return true;
        return retryable_ && attempts_ < 3 && requested &&
            now >= last_attempt_ && now - last_attempt_ >= 750;
    }
    void complete(NativeWalkingInstall result, std::uint64_t now) {
        ++attempts_;
        last_attempt_ = now;
        retryable_ = result == NativeWalkingInstall::Retryable;
    }
private:
    unsigned attempts_{};
    std::uint64_t last_attempt_{};
    bool retryable_{};
};

struct NativeWalkingPulse {
    resonance::unreal::UObject* pawn{};
    void* input{};
    const void* movement_slot{};
    resonance::unreal::UObject* movement{};
    const void* max_speed{};
    const void* velocity{};
    const void* movement_mode{};
    const void* accumulated_input{};
    const void* root_slot{};
    resonance::unreal::UObject* root{};
    const void* position{};
    Vec3 sampled_position{};
    Vec3 world_direction{},stick{};
    double clearance{},side_margin{},acceleration{},braking{},tick{};
    std::optional<double> min_analog_speed;
    NativeGroundTravel travel=NativeGroundTravel::Walking;
    bool sunioo_shore{};
};

// Install only after the executable and loader hashes have been verified.
NativeWalkingInstall install_native_walking();
bool native_walking_ready();
void disable_native_walking();
void queue_native_walking(NativeWalkingPulse);
void clear_native_walking();
bool owns_native_walking_input(resonance::unreal::UObject*,Vec3);
}
