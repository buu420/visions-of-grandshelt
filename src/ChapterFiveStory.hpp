#pragma once

#include "StoryInputValidation.hpp"
#include <algorithm>
#include <cmath>
#include <span>

namespace resonance::chapter_five {

struct Passage {
    int map, phase, goal_map, actor, destination, entry;
    const char* key;
    const char* label;
    const char* instruction;
};

inline constexpr Passage passages[]{
    {2130,5080,2130,1,3190,0,"arcane-library-entrance","Arcane Library entrance",
        "Enter the Arcane Library."},
    {3210,5120,3210,0,3211,3212,"psyche-first-passage","Passage deeper into Fina's psyche",
        "Follow the passage to look for Fina."},
    {3211,5150,3211,10,3212,3215,"psyche-follow-archwitch","Passage deeper into Fina's psyche",
        "Follow Archwitch Fina through the passage."},
    {3212,5160,3210,0,3211,3214,"psyche-return-through-base","Passage back through the Hessian base",
        "Take the passage back through the base to reach the gate."},
    {3211,5160,3210,1,3210,3213,"psyche-return-from-base","Passage back to the gate",
        "Return to the gate to investigate it."},
    {3190,5180,3200,8,2130,2132,"library-mysidia-return","Library exit to Mysidia",
        "Return to Mysidia to reach the tower."},
    {2130,5180,3200,2,1000,2131,"mysidia-tower-road","Mysidia city gate",
        "Leave Mysidia to reach the Tower of Mysidia."},
    {3210,5210,3210,11,3212,4000,"psyche-second-passage","Passage deeper into Fina's psyche",
        "Follow the passage to look for Fina."},
    {3212,5220,3212,13,5195,7001,"psyche-west-passage","Passage deeper into Fina's psyche",
        "Continue along the path."},
    {3212,5230,3212,15,3211,4002,"psyche-east-passage","Passage deeper into Fina's psyche",
        "Continue along the path."},
};

struct MemoryEvent {
    int map, phase, goal_map, actor;
    const char* event;
    const char* label;
    const char* instruction;
};

inline constexpr MemoryEvent memory_events[]{
    {3211,5130,3210,15,"C05_522_01","Path through Fina's psyche",
        "Continue along the path to look for Fina."},
    {3211,5140,3211,16,"C05_523_01","Path after Archwitch Fina",
        "Follow Archwitch Fina down the path."},
    {3212,5150,3211,2,"C05_524_01","Path deeper into Fina's psyche",
        "Continue along the path."},
    {3200,5190,3200,2,"C05_528_01","Top of the Tower of Mysidia",
        "Reach the top of the tower."},
    {3210,5205,3210,14,"C05_530_02","Path through Fina's psyche",
        "Continue along the path."},
    {3212,5210,3212,19,"C05_531_01","Path through Fina's psyche",
        "Continue along the path."},
};

inline constexpr MemoryEvent memory_interactions[]{
    {3210,5160,3210,1,"C05_525_01","Gate in Fina's psyche",
        "Use the interaction control to investigate the gate."},
    {3210,5160,3210,1,"C05_525_01_B","Gate in Fina's psyche",
        "Use the interaction control to investigate the gate."},
    {3210,5165,3210,2,"C05_525_02","Chasm in Fina's psyche",
        "Use the interaction control to investigate the chasm."},
    {3210,5170,3190,27,"Gim_EV_07Mys_MagicBook_SWtoLib","Book back to the library",
        "Use the book to return to the library."},
};

inline constexpr Passage memory_tent_exits[]{
    {3211,0,0,4,3211,6002,"psyche-first-tent-exit","Exit from the first tent","Leave the tent to return to the path."},
    {3211,0,0,5,3211,6004,"psyche-second-tent-exit","Exit from the second tent","Leave the tent to return to the path."},
    {3211,0,0,9,3211,6006,"psyche-third-tent-exit","Exit from the third tent","Leave the tent to return to the path."},
};

inline const Passage* memory_tent_exit(int phase,Vec3 position) {
    if(phase<5130||phase>5160||position.x<-3200.||position.x>-900.||position.z<0.||position.z>450.)return nullptr;
    for(std::size_t i=0;i<std::size(memory_tent_exits);++i)
        if(std::abs(position.y-(105000.+5000.*i))<=1400.)return &memory_tent_exits[i];
    return nullptr;
}

inline bool chapter_goal(std::span<const story_input_detail::FilteredPoint> points,int map) {
    return std::any_of(points.begin(),points.end(),[map](const auto& point) {
        return point.role==0&&point.map_kind==0&&point.map_id==map;
    });
}

template<class Step>
bool chapter_step_matches(const Step& step,int map,int phase,std::span<const story_input_detail::FilteredPoint> points) {
    return step.map==map&&step.phase==phase&&chapter_goal(points,step.goal_map);
}

// The later memories reuse all three map IDs. The journal also lists
// the tower book, which cannot identify the next passage in the camp.
inline const Passage* battlefield_passage(int map,int phase,Vec3 pawn,
        std::span<const story_input_detail::FilteredPoint> points) {
    using story_input_detail::journal_object_goal;
    constexpr static Passage umbra{3211,5250,3211,16,3211,5002,"psyche-umbra",
        "Entrance to Umbra's tent","Enter the tent to speak to Umbra."};
    constexpr static Passage camp{3211,5260,3210,14,3212,4003,"psyche-leave-camp",
        "Passage back to the gate","Return to the gate to investigate it."};
    constexpr static Passage junction{3212,5260,3210,12,3210,4001,"psyche-junction-return",
        "Passage back to the gate","Return to the gate to investigate it."};
    constexpr static Passage crossing{3210,5270,10040,18,10044,0,"psyche-battlefield",
        "Passage to the Battlefield","Go through the gate to the Battlefield."};
    constexpr static Passage causeway{10044,5270,10040,0,10042,2,"psyche-battlefield-crossing",
        "Exit to the next Battlefield section","Continue along the path."};
    constexpr static Passage backtrack{3211,5270,10040,14,3212,4003,"psyche-camp-battlefield",
        "Passage back to the gate","Return to the gate to reach the Battlefield."};
    constexpr static Passage backtrack_junction{3212,5270,10040,12,3210,4001,"psyche-junction-battlefield",
        "Passage back to the gate","Return to the gate to reach the Battlefield."};
    const bool in_camp=map==3211&&pawn.y>73500.&&pawn.y<81000.;
    const bool in_junction=map==3212&&pawn.y>36500.&&pawn.y<46000.;
    if(phase==5250&&in_camp&&journal_object_goal(points,3211,{6,1}))return &umbra;
    if(phase==5260&&journal_object_goal(points,3210,{3,0})) {
        if(in_camp)return &camp;
        if(in_junction)return &junction;
    }
    if(phase==5270&&journal_object_goal(points,10040,{6,0})) {
        if(in_camp)return &backtrack;
        if(in_junction)return &backtrack_junction;
        if(map==3210)return &crossing;
        if(map==10044)return &causeway;
    }
    return nullptr;
}

inline constexpr Vec3 tower_entrance_landing{960.,0.,168.7};
inline bool inside_tower_entrance(Vec3 feet) {
    return feet.x>=-1818.&&feet.x<930.&&std::abs(feet.y)<=640.&&feet.z>=120.&&feet.z<=205.;
}

}
