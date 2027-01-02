#pragma once
namespace resonance {
struct PickupStep {
    enum class Kind { Direct, Passage, Ladder, Lift, Library, Door, Monster, Boat, Rope, ReturnSave, TrailExit,
        Warp, TowerDoor, Bridge, CampExit, Switch, Threshold };
    Kind kind{Kind::Direct};
    int id{},point{},other{-1},map{};
};
}
