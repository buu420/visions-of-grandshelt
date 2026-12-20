#include "../src/ChapterSixShrines.hpp"
#include "../src/ChapterSixRoads.hpp"

#include <iostream>
#include <stdexcept>

using namespace chapter_six_shrines;

namespace {
void require(bool condition, const char* description) {
    if (!condition) throw std::runtime_error(description);
}

void expect_leg(Location location, TrialState state, Kind kind, int id) {
    const auto leg = next_leg(location, state);
    require(leg && leg->kind == kind && leg->id == id, "unexpected shrine continuation");
}

void roads_distinguish_bridge_levels_and_mountain_exit() {
    using namespace resonance::chapter_six_roads;
    using resonance::Vec3;
    const auto low=shrine_road({12218,-18013,1264},true);
    const auto high=shrine_road({12218,-18013,1538},true);
    require(low.front().y < -19000 && low.front().z < 1300 && high.front().z > 1400,
        "under the bridge, return to the ramp instead of joining the deck");
    const auto mountain=shrine_road({16790,-18445,1517},false);
    const auto town=shrine_road({15492,-18753,1303},false);
    require(mountain.front().x>16000 && town.front().z<1400 && town.back().x==mountain.back().x,
        "the mountain and town start at different heights on the way to Gronoa");
    const auto threshold=shrine_road({12164.50,-20277.20,1620.41},true);
    require(threshold.front().x<12170 && threshold.front().y>-20277 && threshold.front().y<-20000 &&
        threshold.back().x==low.back().x,"leave the recessed shrine entrance before joining the road");
    const auto ledge=shrine_road({13104.28,-19709.12,1531.94},true);
    require(ledge.front().x>13200 && ledge.front().y<-19600,"clear the rock before turning toward the ramp");
    const auto across=shrine_road({15492,-18753,1303},true);
    require(across.front().x==town.front().x && across.back().y==low.back().y && across.back().y>-17000,
        "onward from Duggle, turn toward the crossing to Sanctissimus");
    require(town.back().y<-20200 && low.back().x==high.back().x,"keep each entrance distinct");
    const auto ridge=sword_road({16866.6,-18452.74,1499.51});
    const auto valley=sword_road({13830,-17759,1263});
    const auto below_town=sword_road({15492,-18753,1303});
    require(ridge.front().x>16000&&ridge.front().z>1500&&below_town.front().z<1400,
        "Iron Splitter leaves the mountain and Duggle by their own approaches");
    require(valley.front().z<1300&&valley.back().y>-17200&&ridge.back().x==valley.back().x&&
        valley.back().z<1300&&ridge.size()>valley.size(),"the blade is on the low path beneath the crossing");
    for(const auto position:{Vec3{15586,-19270,1394},Vec3{15960,-19187,1514},Vec3{15047,-18392,1536}})
        require(sword_road(position).front().x==below_town.front().x,
            "stay on the rising trail until the west turn above town");
    for(const auto position:{Vec3{12490,-18888,1389},Vec3{12292,-19114,1289}})
        require(sword_road(position).front().x>13000.,
            "keep the final bend until the trail reaches the underpass");
    const auto spur=sword_road({16161,-17661,1541});
    const auto bend=sword_road({15934,-17436,1261});
    require(spur.front().x<16161.&&spur.front().z>1500.&&bend[bend.size()-3].x==15900.,
        "separate the dead end above the sword from the turn on the low path");
    const auto from_shrine=sword_road({12094,-20216,1621});
    require(from_shrine.front().x>13000&&from_shrine.back().x==ridge.back().x,
        "the route from Gronoa Shrine descends the ramp first");
}

void gronoa_routes_each_floor_and_reopens_the_return() {
    expect_leg({3240, 6110, 0, 180}, {}, Kind::Passage, 3);
    const auto down = next_leg({3240, 6110, 1, 40});
    require(down && down->kind == Kind::Ladder && down->id == 0 && down->from_top,
        "the upper stair section leads to the down ladder on its connected side");
    expect_leg({3240, 6110, 3, -3190}, {}, Kind::Lift, 14);
    expect_leg({3240, 6110, 5, -5480}, {}, Kind::Lift, 14);
    require(!next_leg({3240, 6110, 6, -6400}), "the bottom story trigger waits for the bottom floor");
    expect_leg({3240, 6110, 6, -7970}, {}, Kind::WalkEvent, 25);
    expect_leg({3240, 6120, 6, -7980}, {}, Kind::ReturnSave, 15);
    expect_leg({3240, 6120, 1, -390}, {}, Kind::Passage, 4);
    const auto world = next_leg({3240, 6120, 0, 100});
    require(world && world->id == 0 && world->destination_map == 1000 && world->point == 3241,
        "after Elfdrit the entrance returns to the appropriate World point");
    require(!next_leg({3240, 6100, 0, 180}), "entrance sequence must settle before shrine guidance");
}

void shrine_trials_require_the_current_check() {
    const auto opening = next_leg({3250, 6121, 0, 80});
    require(opening && opening->id == 11 && opening->door == 87 && opening->point == 1,
        "the first room uses the authored entrance door and connector");
    expect_leg({3250, 6122, 1, 120}, {false, {}}, Kind::WalkEvent, 72);
    require(!next_leg({3250, 6123, 2, 120}, {{}, false}), "unknown completion does not route to a trial");
    require(!next_leg({3250, 6123, 2, 120}, {false, {}}), "unknown stele state withholds the next trial leg");
    expect_leg({3250, 6123, 2, 120}, {false, false}, Kind::Stele, 101);
    expect_leg({3250, 6123, 2, 120}, {false, true}, Kind::WalkEvent, 73);
    expect_leg({3250, 6123, 2, 120}, {true, {}}, Kind::Passage, 19);
    expect_leg({3250, 6123, 3, 120}, {false, false}, Kind::Stele, 102);
    expect_leg({3250, 6123, 10, 400}, {false, true}, Kind::WalkEvent, 75);
    expect_leg({3250, 6123, 11, 400}, {true, {}}, Kind::Passage, 13);
    require(!next_leg({3250, 6123, 12, 190}, {false, {}}), "the Dragon room needs the second trial segment");
    expect_leg({3250, 6130, 12, 190}, {false, {}}, Kind::WalkEvent, 77);
    expect_leg({3250, 6130, 12, 450}, {true, {}}, Kind::Ladder, 80);
    expect_leg({3250, 6130, 12, 1350}, {true, {}}, Kind::Passage, 2);
}

void lifts_and_courtyard_follow_the_authored_sequence() {
    require(!next_leg({3250, 6123, 13, 220}), "lift route is unavailable before entering the last trial segment");
    expect_leg({3250, 6130, 13, 220}, {}, Kind::Lift, 116);
    expect_leg({3250, 6130, 14, 760}, {}, Kind::Lift, 117);
    expect_leg({3250, 6130, 18, 2760}, {}, Kind::Lift, 119);
    expect_leg({3250, 6130, 16, 1760}, {}, Kind::Lift, 118);
    expect_leg({3250, 6130, 15, 1250}, {}, Kind::Lift, 96);
    expect_leg({3250, 6130, 25, 1250}, {}, Kind::Lift, 96);
    expect_leg({3250, 6130, 26, 2260}, {}, Kind::Lift, 120);
    expect_leg({3250, 6130, 19, 3260}, {}, Kind::Passage, 7);
    require(!next_leg({3250, 6130, 18, 1750}), "area/height mismatch cannot route to a lift on another floor");
    expect_leg({3250, 6140, 21, 100}, {}, Kind::Passage, 8);
    require(!next_leg({3250, 6150, 21, 100}), "the game's native duel NPC takes priority at 6150");
    expect_leg({3250, 6160, 21, 100}, {}, Kind::Passage, 23);
    const auto final = next_leg({3250, 6160, 22, 100});
    require(final && final->id == 3 && final->door == 88 && final->point == 23,
        "the final route is the native chamber passage");
    require(!next_leg({3250, 6170, 22, 100}), "the old chamber route expires on the chapter handoff");
}
}

int main() {
    try {
        roads_distinguish_bridge_levels_and_mountain_exit();
        gronoa_routes_each_floor_and_reopens_the_return();
        shrine_trials_require_the_current_check();
        lifts_and_courtyard_follow_the_authored_sequence();
        std::cout << "Chapter 6 shrine route tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
