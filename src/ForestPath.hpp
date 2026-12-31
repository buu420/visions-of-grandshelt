#pragma once
#include "SurveyedTrail.hpp"

namespace resonance::forest_path {
// Each section has a junction with separate paths to the chest, the
// passage and the outside exit. These are candidate turns only. The
// caller checks the current floor, capsule clearance and live endpoint.
enum class Stop { Entrance, SouthSave, SouthChest, SouthShard, ToNorth,
                  ToSouth, NorthSave, NorthShard, NorthChest, NorthExit };
using Trail=surveyed::Points;
inline std::vector<Vec3> turns(Vec3 feet,Stop stop) {
    using enum Stop;
    if(feet.y<-27000.) {
        constexpr Vec3 fork{-2810,-36549,2};
        constexpr Vec3 entrance[]{fork,{-2640,-37060,2},{-2895,-37310,2},{-2895,-37800,2}};
        constexpr Vec3 chest[]{fork,{-2810,-35750,2},{-2810,-34850,2},{-2810,-33950,2},
            {-2810,-33050,2},{-2810,-32420,2},{-2480,-32110,2},{-1660,-32110,2},
            {-830,-32110,2},{-170,-32110,2},{235,-32000,2}};
        constexpr Vec3 passage[]{fork,{-2198,-36549,2},{-1498,-36549,2},{-938,-36549,2},
            {-238,-36549,2},{322,-36549,2},{1022,-36549,2},{1582,-36549,2},{2142,-36549,2},
            {2702,-36549,2},{3122,-36129,2},{3122,-35849,2},{3122,-35569,2},{3262,-35429,2},
            {3262,-34729,2},{3262,-34169,2},{3262,-33469,2},{3262,-32909,2},
            {3262,-32209,2},{3262,-31649,2},{3262,-31089,2},{3262,-30529,2}};
        Trail goal;
        switch(stop) {
        case Entrance: goal=entrance;break;
        case SouthSave: goal=Trail{entrance}.first(2);break;
        case SouthChest: goal=chest;break;
        case SouthShard: goal=Trail{passage}.first(12);break;
        case ToNorth: goal=passage;break;
        default: return {};
        }
        const surveyed::Trail trails[]{{entrance},{chest},{passage}};
        return surveyed::join(feet,{goal},trails);
    }
    if(feet.y<=35000.)return {};
    constexpr Vec3 fork{-1397,39944,102};
    constexpr Vec3 passage[]{fork,{-1397,40224,102},{-1397,41204,102},{-1397,42184,102},
        {-1397,43164,102},{-1397,44144,102},{-1817,44564,102},{-2657,44564,102},
        {-3497,44564,102},{-4337,44564,102},{-5177,44564,102},{-5597,44144,102},
        {-5597,43164,102},{-5605,42736,102}};
    constexpr Vec3 shard[]{fork,{-1677,39944,102},{-1817,39944,102},{-1957,39804,102},
        {-2657,39804,102},{-3217,39804,102},{-3777,39244,102},{-3777,39104,102},
        {-4057,38684,102},{-4057,38124,102},{-4057,37564,102},{-4197,37424,102}};
    constexpr Vec3 chest[]{fork,{-790,39840,102},{-80,39840,102},{490,39560,102},
        {1010,39020,102},{1010,38200,102},{1004,37387,102}};
    constexpr Vec3 exit[]{fork,{-790,39840,102},{-80,39840,102},{660,39700,102},
        {1400,39700,102},{2100,39680,102}};
    Trail goal;
    switch(stop) {
    case ToSouth: goal=passage;break;
    case NorthSave: goal=Trail{passage}.first(3);break;
    case NorthChest: goal=chest;break;
    case NorthShard: goal=shard;break;
    case NorthExit: goal=exit;break;
    default: return {};
    }
    const surveyed::Trail trails[]{{passage},{shard},{chest},{exit}};
    return surveyed::join(feet,{goal},trails);
}
}
