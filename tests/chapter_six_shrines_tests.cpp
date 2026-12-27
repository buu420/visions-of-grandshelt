#include "../src/ChapterSixShrines.hpp"
#include "../src/SanctissimusSections.hpp"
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

void exploration_keeps_only_the_current_shrine_walk() {
    using namespace resonance::sanctissimus;
    using resonance::Vec3;
    require(check_corner_height({911.73,58998.35,2502},{912,58998,2510},100)&&
        !check_corner_height({911.73,58998.35,2502},{912,58998,2002},100)&&
        !check_corner_height({911.73,58998.35,2502},{996,58794,2510},100),
        "a coincident corner above the landing is distinct from a real vertical transition");
    require(gallery_floor({1119.37,57805.53,2002.15})&&gallery_floor({1116,58420,1502})&&
        gallery_floor({1365,58175,2322})&&!gallery_floor({1365,58175,2002})&&
        !gallery_floor({1116,58420,1752}),"keep the narrow walks continuous at the return turn");
    require(gallery_floor({1121.61,57701.65,2508.63})&&gallery_floor({1824,57786,2002})&&
        !gallery_floor({1121.61,57701.65,2300}),"both rail turns and ramps require live floor checks");
    require(gallery_turn({1243,57638,2506})&&gallery_turn({1221,58862,1515})&&
        !gallery_turn({1243,57638,102})&&!gallery_turn({1243,58300,2506}),
        "anchor the switchback to live feet only around its surveyed turns");
    require(gallery_ramp({1824,57786,2002})&&gallery_ramp({1816,58414,1702})&&
        !gallery_ramp({1816,58414,2002})&&!gallery_ramp({1360,58414,1702}),
        "use verified foot support only on the measured gallery ramp");
    std::vector<Vec3> ramp{{1816,57606,2002},{1824,58920,1510}};
    split_gallery_ramp(ramp);
    require(ramp.size()==4&&ramp[1].y==57810&&ramp[1].z==2002&&ramp[2].y==58810&&ramp[2].z==1502&&
        ramp[1].x>1816&&ramp[2].x<1824,"the second slope starts after the level approach");
    ramp={{1824,58920,1510},{1816,57606,2002}};
    split_gallery_ramp(ramp);
    require(ramp.size()==4&&ramp[1].y==58810&&ramp[2].y==57810,"reverse gallery walk");
    ramp={{1816,58414,1702},{1824,58920,1510}};
    split_gallery_ramp(ramp);
    require(ramp.size()==3&&ramp[1].y==58810,"resume partway down the slope");
    ramp={{1350,57606,2502},{1368,58820,2002}};
    split_gallery_ramp(ramp);
    require(ramp.size()==2,"do not reshape another passage");
    constexpr std::array saves{Vec3{695,26485,1},Vec3{680,47345,1},Vec3{-715,91500,150},
        Vec3{240,101525,3250},Vec3{7545,-285,0}};
    constexpr std::array from{Vec3{474,27472,102},Vec3{2350,47850,302},Vec3{-668,90435,252},
        Vec3{-190,101895,3257},Vec3{7210,0,102}};
    const auto start=section({-360,16060,102});
    require(passage_behind(87)==11&&passage_behind(92)==16&&passage_behind(89)==19&&
            passage_behind(91)==21&&passage_behind(90)==7&&passage_behind(88)==3&&passage_behind(99)<0,
        "the automatic crossing behind each closed door is not a second destination");
    for(std::size_t i=0;i<saves.size();++i) {
        require(!local(start,saves[i]),"no remote save point at the entrance");
        for(std::size_t j=0;j<saves.size();++j)
            require(local(section(from[i]),saves[j])==(i==j),"only the local save point is presented");
    }
    require(!local(section({-4202,0,102}),saves[4]),"the courtyard is separate from the last save");
    const Vec3 chest{1450,57500,1570},shard{1289,59030,2517};
    const auto below=section({350,58250,102}),above=section({890,59050,2602});
    require(!local(start,chest)&&!local(below,chest)&&!local(below,shard)&&local(above,chest)&&local(above,shard),
        "discover gallery pickups on the upper walk");
    require(at_ladder(below,79)&&!descending(below)&&at_ladder(above,79)&&descending(above)&&
        !at_ladder(start,79),"both ends of the gallery ladder");
    const auto trial=section(from[2]),top=section({1540,90750,2052});
    require(at_ladder(trial,80)&&at_ladder(top,80)&&!local(top,saves[2])&&!local(trial,{1500,90750,1250})&&
        local(top,{1500,90750,1250}),"the sixth trial has an upper passage");
    // Eight distinct crossings in the eleven retained-passage reports.
    struct Crossing {Vec3 before,after,gate;};
    for(const auto& test:std::array{
            Crossing{{3978,16060,602},{474,27472,2},{4200,16050,700}},
            Crossing{{2350,37350,202},{50,47850,2},{2950,37350,300}},
            Crossing{{-89,47760,2},{2350,37350,202},{-300,47850,100}},
            Crossing{{-26,37350,2},{2500,27000,202},{-300,37350,100}},
            Crossing{{582,69739,152},{350,58250,2},{650,69875,250}},
            Crossing{{75,58340,2},{650,69390,152},{-150,58250,100}},
            Crossing{{-156,67920,152},{2350,47850,202},{-200,67750,250}},
            Crossing{{-89,26760,2},{3350,16050,602},{-300,27000,100}}})
        require(local(section(test.before),test.gate)&&!local(section(test.after),test.gate),
            "a crossed passage expires in both directions");
    const Vec3 lift_chest{100,99990,2220},lift_shard{92,100654,1672};
    for(int i=0;i<7;++i) {
        const auto level=section({-450,101850,257.+500.*i});
        require(local(level,lift_chest)==(i==4)&&local(level,lift_shard)==(i==3)&&
                local(level,saves[3])==(i==6),"lift landings must not share pickups or saves");
    }
    require(!local(section({-450,101850,900}),lift_shard)&&!local(Section::Unknown,chest),
        "an unverified position cannot reveal another landing");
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
        exploration_keeps_only_the_current_shrine_walk();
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
