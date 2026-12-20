#pragma once
#include "resonance/Core.hpp"
#include <algorithm>
#include <cmath>
#include <optional>
#include <string_view>

namespace resonance::quest_approach {
// Each live event disappears separately. IDs 503 and higher in the same
// scene are different stages and must not be exposed as chase targets.
constexpr std::string_view mog_tag_event(int id) {
    switch(id) {
    case 500:return "SubEv_C05_MogChase_05_NPC01";
    case 501:return "SubEv_C05_MogChase_05_NPC02";
    case 502:return "SubEv_C05_MogChase_05_NPC03";
    default:return {};
    }
}
constexpr bool active_moogle(int id,std::string_view event) {
    return !event.empty()&&event==mog_tag_event(id);
}

// Moogle 1 flies outside both rails, up to seven metres from the centre.
// Sample the bridge opposite its current position, including the ramp.
// The caller still checks each proposed route and live floor.
inline std::optional<Vec3> mog_bridge(int id,Vec3 center,double offset=0.) {
    if(id!=500||!(center.x>=14000.&&center.x<=17150.&&std::abs(center.y-4200.)<=710.))return {};
    const double x=std::clamp(center.x+offset,14500.,16700.);
    const double rise=130.*std::clamp((x-15915.)/375.,0.,1.);
    return Vec3{x,4200.,42.15+rise};
}

// Positive values are native transition IDs. Only the two objectives on
// either side of Amelia's conversation use this route.
constexpr int local=-1,climb=-2,descend=-3;
constexpr int waterfall(int area,bool returning) {
    switch(area) {
    case 0:return returning?11:12;
    case 1:case 2:case 5:return returning?13:climb;
    case 3:return returning?descend:1;
    case 6:return returning?14:local;
    default:return local;
    }
}
inline int factory_warp(Vec3 p) {
    const auto plaza=std::hypot(p.x-10598,p.y-912);
    const auto shops=std::hypot(p.x-17628,p.y-4805);
    const auto house=std::hypot(p.x-16620,p.y+4948);
    if(plaza<=shops&&plaza<=house)return 7;
    return shops<=house?8:13;
}
}
