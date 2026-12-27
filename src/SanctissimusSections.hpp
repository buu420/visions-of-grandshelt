#pragma once
#include "resonance/Core.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

// 08Gro_43 keeps all of its trials loaded. Several rooms have multiple
// overlapping nav volumes. Group the continuous ramps, but split the
// landings where a ladder, a lift or a map transition is required.
namespace resonance::sanctissimus {
enum class Section {
    Unknown, Entrance, First, Second, Third, Gallery, Balcony, Fourth, Fifth,
    Sixth, UpperLadder, LiftBase, LowerLift, LongLanding, ShardLanding,
    ChestLanding, UpperLift, Summit, Courtyard, LastSave, Chamber
};

inline Section section(Vec3 p) {
    using enum Section;
    if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))return Unknown;
    const auto lane=[&](double y){return std::abs(p.y-y)<2100.;};
    if(lane(16050))return Entrance;
    if(lane(27000))return First;
    if(lane(37350))return Second;
    if(lane(47850))return Third;
    if(lane(58250))return p.z<1350.?Gallery:Balcony;
    if(lane(69100))return Fourth;
    if(lane(80000))return Fifth;
    if(lane(90750))return p.z<1050.?Sixth:UpperLadder;
    if(std::abs(p.y-101850.)<3000.) {
        // Both the capsule centre and the interaction anchor are within
        // 200 units of their landing. Leave a gap between moving platforms.
        if(std::abs(p.z-150.)<=200.)return LiftBase;
        if(std::abs(p.z-650.)<=200.)return LowerLift;
        if(std::abs(p.z-1150.)<=200.)return LongLanding;
        if(std::abs(p.z-1650.)<=200.)return ShardLanding;
        if(std::abs(p.z-2150.)<=200.)return ChestLanding;
        if(std::abs(p.z-2650.)<=200.)return UpperLift;
        if(std::abs(p.z-3150.)<=200.)return Summit;
    }
    if(std::abs(p.y)<6000.) {
        if(p.x>=6350.&&p.x<9200.)return LastSave;
        if(p.x>=-5600.&&p.x<3800.)return Courtyard;
    }
    if(lane(-16755))return Chamber;
    return Unknown;
}

// At the hairpins the baked start can be a few centimetres into
// a rail. Recheck from the live feet rather than steering into it.
inline bool gallery_turn(Vec3 p) {
    return p.x>=950.&&p.x<=1520.&&(std::abs(p.y-57620.)<=185.||std::abs(p.y-58890.)<=185.)&&
        (std::abs(p.z-2502.)<=35.||std::abs(p.z-2002.)<=35.||std::abs(p.z-1502.)<=35.);
}

inline bool gallery_ramp(Vec3 p) {
    if(!(p.x>=1700.&&p.x<=1950.&&p.y>=57400.&&p.y<=59200.))return false;
    const double floor=2002.-std::clamp((p.y-57810.)*.5,0.,500.);
    return std::abs(p.z-floor)<=45.;
}

inline bool gallery_floor(Vec3 p) {
    if(gallery_turn(p)||gallery_ramp(p))return true;
    // The narrow return walk shares its horizontal footprint across
    // three levels. Check the whole walk right up to each hairpin.
    if(!(p.y>=57500.&&p.y<=59050.))return false;
    if(p.x>=900.&&p.x<=1210.)
        return std::abs(p.z-2502.)<=35.||std::abs(p.z-2002.)<=35.||std::abs(p.z-1502.)<=35.;
    if(p.x>=1260.&&p.x<=1460.) {
        const double floor=2502.-std::clamp((p.y-57810.)*.5,0.,500.);
        return std::abs(p.z-floor)<=45.;
    }
    return false;
}

// On a replan an intermediate baked corner can coincide with the
// player in XY but sit a few centimetres above the actual floor.
inline bool check_corner_height(Vec3 feet,Vec3 corner,double scale) {
    return gallery_floor(feet)&&gallery_floor(corner)&&
        std::hypot(feet.x-corner.x,feet.y-corner.y)<.01*scale&&
        std::abs(feet.z-corner.z)<=.15*scale;
}

// The native path spans both flat aprons and the slope in one leg.
// At the top it expects the floor to drop before the ramp even starts.
// Split that leg at the observed changes in grade, retaining the native
// horizontal line. Ordinary floor and collision checks still run on it.
inline void split_gallery_ramp(std::vector<Vec3>& points) {
    for(std::size_t i=1;i<points.size();++i) {
        const auto a=points[i-1],b=points[i];
        if(!gallery_ramp(a)||!gallery_ramp(b)||std::abs(a.z-b.z)<45.)continue;
        const auto split=[&](double y,double z) {
            if(y<=std::min(a.y,b.y)+5.||y>=std::max(a.y,b.y)-5.)return;
            const auto x=a.x+(b.x-a.x)*(y-a.y)/(b.y-a.y);
            points.insert(points.begin()+i,Vec3{x,y,z});
            ++i;
        };
        if(a.y<b.y) {split(57810.,2002.);split(58810.,1502.);}
        else {split(58810.,1502.);split(57810.,2002.);}
    }
}

inline bool local(Section here,Vec3 target) {
    return here!=Section::Unknown&&here==section(target);
}

// A shut door and the automatic transition just behind it belong to
// one crossing. The door is the only approach until it opens.
constexpr int passage_behind(int door) {
    switch(door) {
    case 87:return 11;
    case 92:return 16;
    case 89:return 19;
    case 91:return 21;
    case 90:return 7;
    case 88:return 3;
    default:return -1;
    }
}

inline bool at_ladder(Section here,int id) {
    using enum Section;
    return (id==79&&(here==Gallery||here==Balcony))||
           (id==80&&(here==Sixth||here==UpperLadder))||
           (id==81&&here==LiftBase);
}
inline bool descending(Section here) {
    return here==Section::Balcony||here==Section::UpperLadder||here==Section::LiftBase;
}
}
