#pragma once
#include "resonance/Core.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>
#include <string_view>

namespace resonance::chapter_five::library {
struct Platform {
    int id;
    std::wstring_view actor;
    double x,y,first_z,second_z;
    const char* label;
};
inline constexpr std::array platforms{
    Platform{4,L"BP_MapGimmick_Floor_Elevator_Child_C_19",29600.,45319.,4056.,5856.,"Library platform 1"},
    Platform{3,L"BP_MapGimmick_Floor_Elevator_Child_C_17",31057.,46536.,4056.,5851.,"Library platform 2"},
    Platform{1,L"BP_MapGimmick_Floor_Elevator_Child_C_4",29095.,45410.,5853.,2252.,"Library platform 3"},
    Platform{37,L"BP_MapGimmick_Floor_Elevator_Child_C_9",29092.,48186.,4052.,5856.,"Library platform 4"},
    Platform{32,L"BP_MapGimmick_Floor_Elevator_Child_C_12",30335.,48080.,4052.,2253.,"Library platform 5"},
    Platform{33,L"BP_MapGimmick_Floor_Elevator_Child_C_13",30552.,47936.,4051.,5851.,"Library platform 6"},
};
inline constexpr std::wstring_view platform_level=
    L"/Game/Map/Dng/07Mys/07Mys_42/GD/Dng_07Mys_42_01_GD.Dng_07Mys_42_01_GD:PersistentLevel.";
inline constexpr std::wstring_view library_world=
    L"/Game/Map/Dng/07Mys/07Mys_42/Dng_07Mys_42_PL.Dng_07Mys_42_PL";

enum class Floor {
    Entrance, WestRamp, SouthHall, MainHall, WestBalcony, EastBalcony, MiddleBalcony,
    SouthGallery, NorthGallery, ChestBalcony, ForbiddenWing
};
// The upper ledge and the save point below share the Forbidden Wing.
inline bool ledge_above_save(Vec3 p) {
    return p.x>=29500.&&p.x<=32250.&&p.y>=44300.&&p.y<=49300.&&p.z>=11900.&&p.z<=12500.;
}
inline bool other_save_floor(int id,double height) {
    return (id==6&&height>=11000.)||(id==11&&height<11000.);
}
enum class Leg {
    FirstRamp, SecondRamp, EastStairs, Platform1, Platform2, Platform3,
    Platform4, Platform5, Platform6, TomeA, TomeB, TomeC, TomeD, TomeE, Portal, BossTome
};
inline constexpr bool needs_disembark(int platform_id,std::optional<int> pending,bool ride_complete,bool entry_engaged) {
    // The blueprint may still report a completed ride as the player steps
    // back onto the deck. Only the active entry or a previous ride counts.
    return pending==platform_id||(ride_complete&&entry_engaged);
}
struct LandingLink {
    Floor first, second;
    Leg leg;
    Vec3 first_walkway, second_walkway;
    int platform_id{-1};
};
// Walkway anchors are on the adjacent standing surfaces. A route to or from
// a platform still needs its actual deck, boarding volume, and clear collision.
inline constexpr std::array connections{
    LandingLink{Floor::Entrance, Floor::WestRamp, Leg::FirstRamp, {29535,48859,2249}, {29312,48838,2302}},
    LandingLink{Floor::WestRamp, Floor::SouthHall, Leg::SecondRamp, {29288,44760,4033}, {29555,44760,4110}},
    LandingLink{Floor::MainHall, Floor::SouthGallery, Leg::EastStairs, {31695,46535,7662}, {31705,46735,7710}},
    LandingLink{Floor::SouthHall, Floor::MainHall, Leg::Platform1, {29595,45090,4110}, {29600,45090,5910}, 4},
    LandingLink{Floor::SouthHall, Floor::ChestBalcony, Leg::Platform2, {31290,46477,4110}, {31290,46490,5910}, 3},
    LandingLink{Floor::MainHall, Floor::WestBalcony, Leg::Platform3, {29029,45190,5910}, {29005,45191,2310}, 1},
    LandingLink{Floor::MainHall, Floor::MiddleBalcony, Leg::Platform4, {29002,48399,4110}, {29007,48409,5910}, 37},
    LandingLink{Floor::MainHall, Floor::EastBalcony, Leg::Platform5, {30458,48288,4110}, {30449,48287,2310}, 32},
    LandingLink{Floor::MainHall, Floor::NorthGallery, Leg::Platform6, {30701,48104,4110}, {30682,48124,5910}, 33},
};
struct Tome {
    int id;
    Floor floor;
    Leg leg;
    const char* event;
    const char* label;
};
inline constexpr std::array tomes{
    Tome{5, Floor::WestBalcony, Leg::TomeA, "C05_Library_Bookshelf_A", "Monster tome on the west balcony"},
    Tome{8, Floor::EastBalcony, Leg::TomeB, "C05_Library_Bookshelf_B", "Monster tome on the east balcony"},
    Tome{9, Floor::MiddleBalcony, Leg::TomeC, "C05_Library_Bookshelf_C", "Monster tome on the middle balcony"},
    Tome{10, Floor::SouthGallery, Leg::TomeD, "C05_Library_Bookshelf_D", "Monster tome in the south gallery"},
    Tome{31, Floor::NorthGallery, Leg::TomeE, "C05_Library_Bookshelf_E", "Monster tome in the north gallery"},
};
inline std::optional<Floor> floor_at(Vec3 feet) {
    const auto [x,y,z]=feet;
    if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z)||
       x<27220||x>32050||y<44390||y>49210)return {};
    if(z>=11250&&z<=12500)return Floor::ForbiddenWing;
    if(z>=2240&&z<=2410) {
        if(x<=29130&&y<=46325)return Floor::WestBalcony;
        if(x>=30340&&y>=46995&&y<=48875)return Floor::EastBalcony;
    }
    if(z>=5750&&z<=6040) {
        if(x>=30585&&y<=46930)return Floor::ChestBalcony;
        if(x<=29420&&y>=48165)return Floor::MiddleBalcony;
    }
    // Platform six reaches the north gallery's lower landing. Its ramp
    // curves west along the outer wall before reaching the high shelves.
    const bool north_ramp=y>=48465||(x>=30550&&y>=47390);
    const bool north_shelves=y>=47770||(x<=28270&&y>=47535)||
        (x<=28175&&y>=47345)||(x<=27945&&y>=46230);
    if(z>=5790&&z<=7800&&(z<7490?north_ramp:north_shelves))return Floor::NorthGallery;
    if(z>=7570&&z<=8710&&y<=47715) {
        // The east stair is on the main hall until the last landing.
        if(x<31585||y>=46628)return Floor::SouthGallery;
    }
    if(z>=4020&&z<=4270&&x>=29505&&y<=46605)return Floor::SouthHall;
    if(x>=28965&&x<=29225&&y>=45285&&y<=45540&&z>2480&&z<5730)return {};
    const bool at_south_seam=x<29505&&y>=44680&&y<=44845&&z>=3975;
    if(z>=2265&&z<=4155&&((x<=29350&&(z<3975||y<=46605))||at_south_seam))return Floor::WestRamp;
    if(z>=4000&&z<=7725)return Floor::MainHall;
    if(z>=420&&z<=2320&&x>29350)return Floor::Entrance;
    return {};
}
inline bool at_north_gallery_bend(Vec3 feet) {
    return feet.x>=27980.&&feet.x<28260.&&feet.y>=48030.&&feet.y<=48260.&&feet.z>=7670.&&feet.z<=7750.;
}
inline bool at_north_gallery_crest(Vec3 feet) {
    return feet.x>=27980.&&feet.x<=28320.&&feet.y>=48030.&&feet.y<=48435.&&feet.z>=7575.&&feet.z<=7750.;
}
inline bool at_west_ramp_lower_landing(Vec3 feet) {
    return feet.x>=27980.&&feet.x<=29400.&&feet.y>=47585.&&feet.y<=49000.&&
        feet.z>=2270.&&feet.z<=2340.;
}
inline constexpr const LandingLink* connection(Leg leg) {
    for(const auto& link:connections)if(link.leg==leg)return &link;
    return nullptr;
}
inline constexpr const LandingLink* platform_connection(int id) {
    for(const auto& link:connections)if(link.platform_id==id&&id>=0)return &link;
    return nullptr;
}
inline bool at_ramp_step(Vec3 a,Vec3 b) {
    for(const auto& link:connections) {
        if(link.platform_id>=0)continue;
        const auto inside=[&](Vec3 p) {
            const auto& first=link.first_walkway;
            const auto& second=link.second_walkway;
            return p.x>=std::min(first.x,second.x)-45&&p.x<=std::max(first.x,second.x)+45&&
                p.y>=std::min(first.y,second.y)-45&&p.y<=std::max(first.y,second.y)+45&&
                p.z>=std::min(first.z,second.z)-25&&p.z<=std::max(first.z,second.z)+25;
        };
        if(inside(a)&&inside(b))return true;
    }
    return false;
}
inline std::optional<Leg> next_leg(Floor start,std::span<const int> unfinished,bool portal_open) {
    const auto visible=[&](const Tome& tome){return std::find(unfinished.begin(),unfinished.end(),tome.id)!=unfinished.end();};
    for(const auto& tome:tomes)if(tome.floor==start&&visible(tome))return tome.leg;
    if(portal_open&&start==Floor::ForbiddenWing)return Leg::BossTome;
    if(portal_open&&start==Floor::NorthGallery)return Leg::Portal;
    const auto tome=std::find_if(tomes.begin(),tomes.end(),visible);
    if(!portal_open&&tome==tomes.end())return {};
    const auto goal=portal_open?Floor::NorthGallery:tome->floor;
    // Follow the tree of authored landings to the first visible objective.
    // Prefer a tome on the player's current floor before crossing a platform.
    const auto find=[&](auto&& self,Floor from,std::optional<Floor> previous)->std::optional<Leg> {
        for(const auto& link:connections) {
            if(link.first!=from&&link.second!=from)continue;
            const auto next=link.first==from?link.second:link.first;
            if(next==previous)continue;
            if(next==goal||self(self,next,from))return link.leg;
        }
        return {};
    };
    return find(find,start,{});
}
}
