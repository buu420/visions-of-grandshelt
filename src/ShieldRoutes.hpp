#pragma once
#include "resonance/Core.hpp"
#include <array>
#include <cmath>
#include <span>
#include <optional>
#include <vector>

namespace resonance::shield {
enum class Clue { Guard, Note, Soldier };

// The two wings share a stair landing. Build both directions from the
// same surveyed turns, then let the live capsule and door decide each leg.
inline constexpr std::array guard_stairs{
    Vec3{-12900.,0.,792.},Vec3{-12900.,-415.,792.},Vec3{-12900.,-1175.,1182.},
    Vec3{-12900.,-1910.,1182.},Vec3{-12900.,-2560.,1182.},Vec3{-12900.,-3200.,1182.},Vec3{-12478.,-3200.,1182.}
};
inline constexpr std::array note_stairs{
    Vec3{-12900.,0.,792.},Vec3{-12900.,415.,792.},Vec3{-12900.,1175.,1182.},
    Vec3{-12900.,1870.,1182.},Vec3{-12900.,2585.,1182.},Vec3{-12940.,2750.,1182.},
    Vec3{-12940.,3355.,1182.},Vec3{-12940.,3960.,1182.},Vec3{-13325.,4345.,1182.},
    Vec3{-13325.,5005.,1182.},Vec3{-13280.,5600.,1182.}
};
inline constexpr std::array lower_stairs{
    Vec3{-12900.,0.,792.},Vec3{-13270.,0.,792.},Vec3{-13490.,0.,669.},Vec3{-13985.,0.,402.},Vec3{-14700.,0.,402.},
    Vec3{-14700.,-510.,402.},Vec3{-14530.,-680.,402.},Vec3{-14530.,-1275.,402.},
    Vec3{-14530.,-1870.,402.},Vec3{-14530.,-2570.,402.},Vec3{-14530.,-3220.,402.},Vec3{-14530.,-3890.,402.},
    Vec3{-14530.,-4560.,402.},Vec3{-14530.,-5210.,402.},Vec3{-14530.,-5900.,402.},
    Vec3{-14010.,-6420.,402.},Vec3{-13523.,-6907.,402.}
};
inline int door(Clue clue) {return clue==Clue::Guard?5:clue==Clue::Note?3:0;}

inline Clue wing(Vec3 feet) {
    if(feet.z<600.||(feet.x<-13400.&&std::abs(feet.y)<500.))return Clue::Soldier;
    return feet.y<0.?Clue::Guard:Clue::Note;
}
inline bool indoors(Vec3 feet,Clue from) {
    return feet.z>1050.&&((from==Clue::Guard&&feet.y<-2400.&&feet.x>-12379.)||
        (from==Clue::Note&&feet.y>5100.&&feet.x>-13180.));
}
inline std::vector<Vec3> leave_room(Clue from,bool other_aisle) {
    if(from==Clue::Guard) {
        // A table separates the soldier from the wall. Players can finish
        // the conversation on either side of it.
        if(other_aisle)return {{-12225.,-2790.,1182.},{-12225.,-3200.,1182.},{-12280.,-3200.,1182.}};
        return {{-11930.,-2550.,1182.},{-11625.,-2550.,1182.},{-11625.,-2850.,1182.},
                {-11625.,-3200.,1182.},{-12080.,-3200.,1182.},{-12280.,-3200.,1182.}};
    }
    if(other_aisle)return {{-11033.,5600.,1182.},{-11633.,5600.,1182.},{-12233.,5600.,1182.},
        {-12608.,5600.,1182.},{-13080.,5600.,1182.}};
    return {{-11100.,6275.,1182.},{-11700.,6275.,1182.},{-12405.,6275.,1182.},
        {-12755.,5925.,1182.},{-13080.,5600.,1182.}};
}
inline std::vector<Vec3> castle(Vec3 feet,Clue target,bool other_aisle=false) {
    using enum Clue;
    const auto from=wing(feet);
    const auto stairs=[](Clue clue)->std::span<const Vec3> {
        if(clue==Guard)return guard_stairs;
        if(clue==Note)return note_stairs;
        return lower_stairs;
    };
    std::vector<Vec3> turns;
    if(from!=target) {
        if(indoors(feet,from))turns=leave_room(from,other_aisle);
        const auto back=stairs(from);
        turns.insert(turns.end(),back.rbegin(),back.rend()-1);
    }
    const auto toward=stairs(target);
    turns.insert(turns.end(),toward.begin(),toward.end());
    return turns;
}

enum class Ruins { None, Outer, SideRoom, BridgeReturn, Teleport, Lower, Inner, Beyond };
inline Ruins ruins(int area,Vec3 p,std::optional<bool> fallen,std::optional<bool> repaired) {
    using enum Ruins;
    if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))return None;
    if(area==7)return SideRoom;
    if(area==2)return Inner;
    if(area==4)return Beyond;
    if(area==0&&p.z<-1000.)return Lower;
    const bool broken=fallen==true&&repaired==false;
    if((area==0||area==5)&&p.z>-500.)return broken?Teleport:Outer;
    // At the collapsed span the two banks share one area. Only turn
    // back on the entrance side. Never send the player back from below.
    if((area==1||area==6)&&p.y<10700.&&p.z>-500.&&broken)return BridgeReturn;
    return None;
}
}
