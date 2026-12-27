#include "resonance/FlightGuidance.hpp"
#include "resonance/MerchantShips.hpp"
#include "resonance/Navigation.hpp"
#include "resonance/BeaconHaptics.hpp"
#include "../src/ChapterThreeBoats.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace resonance;
namespace {
void require(bool ok,const char* why) {if(!ok) throw std::runtime_error(why);}
using Mode=NavigationMode;
void checked_ground(NavigationFrame& f) {
    f.path_id=1;
    GroundProbe probe{[](Vec3,Vec3)->std::optional<bool>{return false;},[](Vec3 p)->std::optional<Vec3>{return p;}};
    f.ground=plan_ground_coverage(f.path,f.path_id,GroundBudget{},probe);
}
NavigationFrame frame(double now=0,Vec3 position={0,0,0}) {
    NavigationFrame f{"field-1","player-1","target-1","Door",position,
        {{{0,0,0},{-200,0,0},{-200,400,0}},{1,0,0},{0,1,0},100,true,false},
        now,now,true,true,false,false,true};
    checked_ground(f);return f;
}
std::string speech(const NavigationUpdate& out) {
    std::string text;for(const auto& s:out.speech) {if(!text.empty())text+=' ';text+=s.text;}return text;
}
bool near(double a,double b) {return std::abs(a-b)<1e-6;}
void verified_pickup_guidance() {
    for(const auto mode:{Mode::Automatic,Mode::Manual}) {
        NavigationFollower follower;
        auto f=frame();f.use_beacon=true;f.target_label="Tablet Shard";
        f.path={};f.walking_path=false;f.ground.reset();f.checking_route=true;
        f.require_route=true;
        f.shard_bearing=NavigationFrame::ShardBearing{{300,0,400},{1,0,0},{0,1,0},100};
        f.route_unavailable_reason="No walking route.";
        const auto pending=follower.start(mode,f);
        require(!pending.beacon&&!pending.movement&&pending.mode==mode&&
            speech(pending).find("Waiting for a walking route")!=std::string::npos&&
            speech(pending).find("walking on")==std::string::npos,"no cue or premature start while checking a pickup");
        const auto again=follower.observe(f);
        require(again.speech.empty()&&!again.beacon&&!again.movement,"no repeating speech or misleading direction");
        auto restored=frame(.2);restored.use_beacon=true;
        const auto valid=follower.observe(restored);
        require(valid.mode==mode&&valid.beacon&&(!!valid.movement==(mode==Mode::Automatic))&&
            speech(valid).find("Walking route available")!=std::string::npos,"only resume with verified ground");
        f.checking_route=false;
        const auto blocked=follower.observe(f);
        require(blocked.mode==Mode::Off&&!blocked.beacon&&!blocked.movement&&
            speech(blocked).find("No walking route")!=std::string::npos,"explain blocked pickups and disarm");
        f.checking_route=true;
        follower.start(mode,f);
        require(follower.toggle(mode,f).mode==Mode::Off,"cancel pending search");
    }
}
void shard_direction_only() {
    NavigationFollower follower;
    auto f=frame();f.use_beacon=true;f.target_label="Tablet Shard";
    f.path={};f.walking_path=false;f.ground.reset();f.route_unavailable_reason="Call the first elevator down to reach this pickup.";
    f.shard_bearing=NavigationFrame::ShardBearing{{300,0,400},{1,0,0},{0,1,0},100};
    auto out=follower.start(Mode::Manual,f);
    require(out.beacon&&near(out.beacon->remaining_metres,5)&&near(out.beacon->azimuth_degrees,90)&&
        speech(out).find("Direction only")!=std::string::npos&&speech(out).find("first elevator")!=std::string::npos&&!out.movement,"unrouted shard bearing");
    f.shard_bearing->offset.x=-300;
    out=follower.observe(f);
    require(out.beacon&&near(out.beacon->azimuth_degrees,-90)&&out.speech.empty(),"update direction silently");
    auto restored=frame(.2);restored.use_beacon=true;
    out=follower.observe(restored);
    require(out.beacon&&speech(out).find("Walking route available")!=std::string::npos,"recover the walking path");
    NavigationFollower handover;
    const auto transferred=handover.start(Mode::Automatic,f);
    require(transferred.mode==Mode::Manual&&!transferred.movement&&transferred.beacon&&
        speech(transferred).find("Automatic walking unavailable. Direction only.")!=std::string::npos,
        "no automatic input on a bearing");
    require(speech(transferred).find("Automatic walking on")==std::string::npos,
        "announce only the mode that actually started");
    const auto recovered=handover.observe(restored);
    require(recovered.mode==Mode::Manual&&!recovered.movement&&recovered.beacon,"recovery stays manual");
    auto invalid=f;invalid.shard_bearing->scale=0;
    require(NavigationFollower{}.start(Mode::Automatic,invalid).mode==Mode::Off,"bad bearing cannot start a handover");
    follower.start(Mode::Manual,f);f.target_available=false;
    require(follower.observe(f).mode==Mode::Off,"remove collected shard guidance");
    f.target_available=true;f.shard_bearing->scale=0;
    require(follower.start(Mode::Manual,f).mode==Mode::Off,"reject unreadable scale");
}
void rowing_around_obstacles() {
    using namespace resonance::chapter_three;
    const Vec3 start{40,80,12},goal{440,80,12};
    const auto clear=[](Vec3 a,Vec3 b) {
        if(a.z!=12||b.z!=12)return false;
        for(int i=0;i<=100;++i) {
            const auto fraction=i/100.;
            const auto x=a.x+(b.x-a.x)*fraction,y=a.y+(b.y-a.y)*fraction;
            if(x>=180&&x<=280&&y<=190)return false;
        }
        return true;
    };
    const Crossing pool{3080,11,-1,L"Dock","Landing",goal,{0,480,0,290},{}};
    const auto route=rowing_path(start,goal,pool,clear);
    require(route.size()>2&&near(route.front().x,start.x)&&near(route.back().x,goal.x),
        "a rowing route must get around the wall and end at the same landing");
    for(std::size_t i=1;i<route.size();++i)
        require(pool.water.contains(route[i])&&clear(route[i-1],route[i]),
            "every rowing edge needs verified clearance inside the active pool");
    auto narrow=pool;narrow.water.max_y=180;
    require(rowing_path(start,goal,narrow,clear).empty(),"a disconnected landing must not get a shortcut");
    require(rowing_path({-40,80,12},goal,pool,clear).empty(),"the route cannot start outside this pool");
    using enum StoryCrossing;
    const auto shrine_entry=raft_exits(3110,{750,43514,70});
    const auto shrine_middle=raft_exits(3110,{-200,51450,55});
    const auto shrine_right=raft_exits(3110,{-200,52100,50});
    require(shrine_entry.size()==4&&shrine_entry[1]==ShrineMiddlePassage&&shrine_entry[2]==ShrineRightPassage&&
        crossing(ShrineMiddlePassage)->entry==8&&crossing(ShrineRightPassage)->entry==9,
        "both optional Water Shrine channels are named from the first raft room");
    require(shrine_middle.size()==2&&shrine_middle.front()==ShrineMiddleLanding&&
        shrine_right.size()==2&&shrine_right.front()==ShrineRightLanding,
        "the chest landing and return channel stay on the current branch");
    const auto cave_side=raft_exits(3080,{-220,67645,80});
    const auto cave_main=raft_exits(3080,{-220,69310,100});
    require(cave_side.size()==2&&cave_side[0]==CaveSideChestDock&&cave_side[1]==CaveHiddenReturn&&
        cave_main.size()==3&&cave_main[0]==CaveUpperPassage&&cave_main[1]==CaveLastChestDock&&
        raft_exits(3110,{-220,67645,80}).empty(),
        "the isolated Cave of Waters side chamber cannot select the main pool's exits");
}
void native_walking_basis() {
    WalkingBasisFlags flags{false,false,false,false};
    require(walking_yaw_source(flags)==WalkingYawSource::Control,"ordinary input must use native control rotation");
    flags.external=true;
    require(walking_yaw_source(flags)==WalkingYawSource::ViewTarget,"the external flag must select the view target");
    flags.internal=true;
    require(walking_yaw_source(flags)==WalkingYawSource::UnitCamera,"internal rotation takes priority over external rotation");
    flags.internal=false;flags.force_internal=true;
    require(walking_yaw_source(flags)==WalkingYawSource::UnitCamera,"the native override byte must select the unit camera");
    flags.vertical=true;
    require(!walking_yaw_source(flags),"vertical input must not be described as ordinary ground walking");
    for(int missing=0;missing<4;++missing) {
        WalkingBasisFlags unknown{false,false,false,false};
        if(missing==0)unknown.internal.reset();
        if(missing==1)unknown.external.reset();
        if(missing==2)unknown.force_internal.reset();
        if(missing==3)unknown.vertical.reset();
        require(!walking_yaw_source(unknown),"an unreadable native mode flag cannot guess an input frame");
    }
    for(double yaw:{0.,90.,-90.,180.,450.,-450.}) {
        const auto axes=walking_axes(yaw);require(axes.has_value(),"finite native headings must resolve");
        require(near(std::hypot(axes->right.x,axes->right.y),1)&&near(std::hypot(axes->up.x,axes->up.y),1)&&
            near(axes->right.x*axes->up.x+axes->right.y*axes->up.y,0)&&axes->right.z==0&&axes->up.z==0,
            "native horizontal input axes must be unit length and perpendicular");
        PathSnapshot p{{{0,0,0},{axes->up.x*200,axes->up.y*200,0},{axes->up.x*200+axes->right.x*400,axes->up.y*200+axes->right.y*400,0}},
            axes->right,axes->up,100,true,false};
        require(describe_route(p)=="up 2 metres, then right 4 metres","both native positive input axes must match spoken controls at every heading");
    }
    const auto zero=walking_axes(0),quarter=walking_axes(90);
    require(zero&&near(zero->right.y,1)&&near(zero->up.x,1)&&quarter&&near(quarter->right.x,-1)&&near(quarter->up.y,1),
        "the exact executable's +Y right / +X up constants must set the handedness");
    PathSnapshot logged{{{-85.486352,50000,5102.149999},{4777.000862,49996.999836,5132.983201}},quarter->right,quarter->up,100,true,false};
    require(describe_route(logged)=="left 49 metres","the real native result must be speakable at a 90-degree input heading");
    logged.right=zero->right;logged.up=zero->up;
    require(describe_route(logged)=="up 49 metres","the same native result must follow the actual control heading");
    require(!walking_axes(std::numeric_limits<double>::quiet_NaN())&&!walking_axes(std::numeric_limits<double>::infinity()),
        "nonfinite native headings must remain unavailable");
}
void activation_endpoint_arrival() {
    auto f=frame(0,{60,0,0});f.path.points={{0,0,0},{100,0,0}};f.arrival_metres=.05;
    checked_ground(f);NavigationFollower precise;
    require(precise.start(Mode::Manual,f).mode==Mode::Manual,"a narrow exit approach must not stop at the ordinary half-metre distance");
    f.sample_seconds=.1;f.position={98,0,0};
    require(precise.observe(f).mode==Mode::Off,"the approach stops inside its verified smaller arrival radius");
    f=frame(0,{60,0,0});f.path.points={{0,0,0},{100,0,0}};checked_ground(f);NavigationFollower normal;
    require(normal.start(Mode::Manual,f).mode==Mode::Off,"ordinary point targets keep their existing arrival distance");
    for(double invalid:{0.,.001,.51,std::numeric_limits<double>::quiet_NaN()}) {
        f=frame();f.arrival_metres=invalid;NavigationFollower guarded;
        require(guarded.start(Mode::Manual,f).mode==Mode::Off,"an unreadable or unsupported arrival radius cannot start navigation");
    }
    f=frame();f.path={};f.ground.reset();f.activation_reached=true;
    NavigationFollower overlapping;
    const auto arrived=overlapping.start(Mode::Automatic,f);
    require(arrived.mode==Mode::Off&&!arrived.movement&&speech(arrived).find("At the target's activation area")!=std::string::npos,
        "live activation overlap stops without a path or movement");
    f.arrival_message="At the door to the hall. Walk through the door.";
    const auto doorway=overlapping.start(Mode::Automatic,f);
    require(doorway.mode==Mode::Off&&!doorway.movement&&speech(doorway)==f.arrival_message,
        "a door leg stops and gives the user the crossing instruction");
    f.target_available=false;
    require(speech(overlapping.start(Mode::Automatic,f)).find("activation area")==std::string::npos,
        "stale target geometry cannot report arrival");

    for(const auto mode:{Mode::Manual,Mode::Automatic}) {
        NavigationFollower crossing;
        auto leg=frame();
        leg.use_beacon=true;
        leg.wait_for_door=true;
        leg.arrival_message="Wait for the door to open.";
        require(crossing.start(mode,leg).mode==mode,"navigation must start toward the intermediate door");
        leg.sample_seconds=.25;
        leg.path_sample_seconds=.25;
        leg.position=leg.path.points.back();
        const auto at_door=crossing.observe(leg);
        require(at_door.mode==mode&&!at_door.reached_target&&!at_door.movement&&!at_door.beacon&&
            speech(at_door).find(leg.arrival_message)!=std::string::npos,
            "navigation must wait at the door with the target still selected");
        leg.sample_seconds=.35;
        const auto still_opening=crossing.observe(leg);
        require(still_opening.mode==mode&&still_opening.speech.empty(),
            "the same opening door must not repeat the wait instruction");
        auto onward=frame(.55,leg.position);
        onward.use_beacon=true;
        onward.path.points={leg.position,{leg.position.x,leg.position.y+200.,leg.position.z}};
        checked_ground(onward);
        ++onward.path_id;
        onward.ground->path_id=onward.path_id;
        const auto resumed=crossing.observe(onward);
        require(resumed.mode==mode&&(mode==Mode::Manual?resumed.beacon.has_value():resumed.movement.has_value()),
            "navigation must resume to the same target once the passage is clear");
    }
}
void native_agent_and_speed_policy() {
    require(navmesh_supports_capsule(20,66.666664,20,66.666664,18.666666,33.333332),
        "the actual field capsule fits the default mesh despite the separate LocalMap mesh");
    require(!navmesh_supports_capsule(20,66.666664,20,66.666664,25,33)&&
        !navmesh_supports_capsule(20,66.666664,20,66.666664,18,40),"a mesh for a smaller or shorter agent must not authorize automatic walking");
    require(!navmesh_supports_capsule(56,200,20,66.666664,18,33)&&
        !navmesh_supports_capsule(20,66,20,66,0,33),"mismatched native/config values and invalid capsule dimensions must fail closed");
}
void capsule_speed_bound() {
    const auto conservative=capsule_input_scale(196,0,15000,2600,.4);
    const auto analog=capsule_input_scale(196,0,15000,2600,.4,WalkingAnalogSpeed{1300,0});
    require(conservative&&*conservative>0&&*conservative<.08f,
        "the acceleration-only limit reproduces the old Shrine creep");
    require(analog&&*analog>.30f&&*analog<.33f,
        "the exact native analog cap permits a useful pulse within the same braking distance");
    require(capsule_input_scale(196,450,15000,2600,.4,WalkingAnalogSpeed{1300,0})==0.f,
        "existing velocity above the limit must brake");
    require(capsule_input_scale(196,0,15000,2600,.4,WalkingAnalogSpeed{1300,500})==conservative,
        "an analog floor above the verified bound cannot authorize faster input");
    const auto close=capsule_input_scale(2,0,15000,2600,.4,WalkingAnalogSpeed{1300,0});
    require(close&&*close>0&&*close<.004f,"a close approach must still slow down");
    require(!capsule_input_scale(196,0,0,2600,.4),"invalid kinematics must fail closed");
    const auto full_walk=capsule_input_scale(800,0,15000,2600,.4,WalkingAnalogSpeed{750,0},.8f);
    const auto full_dash=capsule_input_scale(800,0,15000,2600,.4,WalkingAnalogSpeed{1000,0},1.f);
    require(full_walk==.8f&&full_dash==1.f,"verified runway must allow the game's normal pace and Dash gain");
    const auto braking_walk=capsule_input_scale(80,450,15000,2600,.4,WalkingAnalogSpeed{750,0},.8f);
    require(braking_walk==0.f,"native walking must still coast down near a waypoint");
    const auto axes=walking_axes(90);
    const auto stick=axes?walking_stick({0,1,0},*axes):std::nullopt;
    require(stick&&near(stick->x,0)&&near(stick->y,1),"native stick axes must invert the verified world heading");
}
void manual_and_auto() {
    NavigationFollower manual;
    auto f=frame();
    auto out=manual.toggle(Mode::Manual,f);
    require(out.mode==Mode::Manual&&!out.movement&&!out.stopped_auto,"manual guidance must start without generating movement");
    require(speech(out).find("left 2 metres, then up 4 metres")!=std::string::npos,"initial guidance must use native route legs and metre scale");
    require(speech(out).find("Spoken guidance on")!=std::string::npos,"manual start must announce its mode");
    f.sample_seconds=.1;f.path_sample_seconds=0;
    require(manual.observe(f).speech.empty(),"unchanged route must not chatter every tick");
    require(!manual.observe(f).movement,"manual observe must never generate movement");
    f=frame(10);f.manual_input=true;
    out=manual.observe(f);
    require(out.mode==Mode::Manual&&out.speech.empty(),"manual mode must allow standing and physical input without a block timeout");
    out=manual.observe(f,true);
    require(speech(out).find("left 2 metres")!=std::string::npos,"explicit status must repeat current route guidance");
    out=manual.toggle(Mode::Manual,f);
    require(out.mode==Mode::Off&&!out.stopped_auto&&!out.speech.empty(),"manual toggle off must not release physical player input");

    NavigationFollower automatic;
    out=automatic.toggle(Mode::Automatic,frame());
    require(out.mode==Mode::Automatic&&out.movement,"deliberate automatic start must supply a movement direction");
    require(near(out.movement->x,-1)&&near(out.movement->y,0)&&near(out.movement->z,0),"automatic movement must follow the first actual path segment in world space");
    require(speech(out).find("Automatic walking on")!=std::string::npos,"automatic start must announce its mode");
    out=automatic.toggle(Mode::Automatic,frame(.1));
    require(out.mode==Mode::Off&&out.stopped_auto&&!out.movement,"automatic toggle off must release generated movement");
    require(automatic.observe(frame(.2)).mode==Mode::Off&&!automatic.observe(frame(.2)).movement,"observe must never restart an inactive follower");
}
void corners_and_replanning() {
    NavigationFollower s;s.start(Mode::Automatic,frame());
    auto f=frame(.1,{-100,0,0});f.path_sample_seconds=0;
    auto out=s.observe(f);
    require(out.movement&&near(out.movement->x,-1)&&out.speech.empty(),"moving along one leg must keep direction without distance chatter");
    f=frame(.2,{-195,0,0});f.path_sample_seconds=0;
    out=s.observe(f);
    require(out.movement&&out.movement->y>.99,"near a native bend must follow the next path leg");
    require(speech(out).find("up 4 metres")!=std::string::npos,"reaching a bend must announce the next sequential leg");
    f=frame(.3,{-200,100,0});f.path_sample_seconds=0;
    out=s.observe(f);
    require(out.movement&&near(out.movement->x,0)&&near(out.movement->y,1)&&out.speech.empty(),"a consumed waypoint must stay consumed until the next fresh path");
    f.path_sample_seconds=.3;f.path.points={{-200,100,0},{-200,400,0}};
    checked_ground(f);
    out=s.observe(f);
    require(out.movement&&near(out.movement->y,1)&&out.speech.empty(),"fresh replanning must preserve useful direction without repeating it");

    NavigationFollower overshoot;overshoot.start(Mode::Automatic,frame());
    f=frame(.1,{-220,0,0});f.path_sample_seconds=0;
    out=overshoot.observe(f);
    require(out.movement&&out.movement->y>.99,"passing a waypoint inside its corridor must not turn back toward the old corner");

    NavigationFollower rotated;
    f=frame();f.path.right={0,1,0};f.path.up={-1,0,0};
    out=rotated.start(Mode::Automatic,f);
    require(out.movement&&near(out.movement->x,-1)&&near(out.movement->y,0),"camera orientation must not rotate native world movement");
    require(speech(out).find("up 2 metres, then right 4 metres")!=std::string::npos,"spoken guidance must follow the current camera axes");
}
void cancellation_guards() {
    for(int guard=0;guard<13;++guard) {
        NavigationFollower s;s.start(Mode::Automatic,frame());
        auto f=frame(.1);
        if(guard==0)f.manual_input=true;
        if(guard==1)f.foreground=false;
        if(guard==2)f.field_eligible=false;
        if(guard==3)f.path.valid=false;
        if(guard==4)f.path.partial=true;
        if(guard==5)f.walking_path=false;
        if(guard==6)f.target="target-2";
        if(guard==7)f.world="field-2";
        if(guard==8)f.player="player-2";
        if(guard==9)f.path.world_to_metres=0;
        if(guard==10)f.position.x=std::numeric_limits<double>::quiet_NaN();
        if(guard==11)f.path.points[1].y=std::numeric_limits<double>::infinity();
        if(guard==12)f.path.right={0,0,0};
        const auto out=s.observe(f);
        require(out.mode==Mode::Off&&out.stopped_auto&&!out.movement&&!out.speech.empty(),"any physical/control/context/path guard must cancel automatic movement with feedback");
        require(s.observe(frame(.2)).mode==Mode::Off&&!s.observe(frame(.2)).movement,"guard cancellation must not automatically restart the prior target");
    }
    NavigationFollower manual;manual.start(Mode::Manual,frame());
    auto f=frame(.1);f.field_eligible=false;
    auto out=manual.observe(f);
    require(out.mode==Mode::Off&&!out.stopped_auto,"losing native field control must stop manual guidance without touching physical input");
    NavigationFollower target;target.start(Mode::Manual,frame());
    f=frame(.1);f.target="new-target";
    require(target.observe(f).mode==Mode::Off,"selection change must stop guidance instead of silently following a new target");
    require(target.observe(f).speech.empty(),"target cancellation must be deduplicated");
}
void freshness_blocking_and_geometry() {
    NavigationFollower stale;stale.start(Mode::Automatic,frame());
    auto f=frame(.61);f.path_sample_seconds=0;
    auto out=stale.observe(f);
    require(out.mode==Mode::Off&&out.stopped_auto,"paths older than .6 seconds must stop automatic movement");
    for(int guard=0;guard<6;++guard) {
        NavigationFollower s;
        f=frame();
        if(guard==0)f.path_sample_seconds=1;
        if(guard==1)f.sample_seconds=std::numeric_limits<double>::quiet_NaN();
        if(guard==2)f.path.points={{0,0,0},{0,0,200}};
        if(guard==3)f.path.points={{1000,0,0},{1200,0,0}};
        if(guard==4)f.path.points.resize(1);
        if(guard==5)f.path.up={1,0,0};
        out=s.start(Mode::Automatic,f);
        require(out.mode==Mode::Off&&!out.movement&&!out.speech.empty(),"future timestamps, nonfinite clocks and unsupported geometry must refuse activation");
    }
    NavigationFollower blocked;blocked.start(Mode::Automatic,frame());
    for(double time:{.25,.5,.75,1.0,1.25}) {
        out=blocked.observe(frame(time));
        require(out.mode==Mode::Automatic&&out.movement,"fresh replans must not cause premature blockage");
    }
    out=blocked.observe(frame(1.51));
    require(out.mode==Mode::Automatic&&out.replan==NavigationReplan::Blocked&&!out.movement,
        "stalled automatic walking asks for a route from the actual position before giving up");
    f=frame(1.6);f.path_id=2;f.ground->path_id=2;
    require(blocked.observe(f).movement.has_value(),"a replacement route may make a fresh attempt");
    out=blocked.observe(frame(3.02));
    require(out.mode==Mode::Off&&out.stopped_auto&&speech(out).find("blocked")!=std::string::npos,
        "replanning the same blocked approach cannot reset the retry indefinitely");
    NavigationFollower startup;startup.start(Mode::Automatic,frame());
    for(double time:{1.6,3.2}) {
        f=frame(time);f.beginning_movement=true;
        out=startup.observe(f);
        require(out.mode==Mode::Automatic&&out.movement&&out.replan==NavigationReplan::None,
            "waiting for the first native walking input must not report a blocked route");
    }
    out=startup.observe(frame(4.71));
    require(out.replan==NavigationReplan::Blocked&&out.mode==Mode::Automatic,
        "the blockage timer must take effect after the first input startup ends");
    NavigationFollower progress;progress.start(Mode::Automatic,frame());
    f=frame(1,{-20,0,0});
    out=progress.observe(f);
    require(out.mode==Mode::Automatic,"actual forward travel must reset the blocked timer");
    f=frame(2,{-40,0,0});
    require(progress.observe(f).mode==Mode::Automatic,"continued native movement must remain active beyond 1.5 total seconds");
    NavigationFollower reverse;reverse.start(Mode::Automatic,frame(1));
    f=frame(.9);
    require(reverse.observe(f).mode==Mode::Off,"backward monotonic time must cancel navigation");
}
void arrival_and_explicit_mode_switch() {
    NavigationFollower endpoint;
    auto f=frame();f.path.points={{0,0,0},{40,0,0}};
    checked_ground(f);
    auto out=endpoint.start(Mode::Automatic,f);
    require(out.mode==Mode::Off&&!out.movement&&speech(out).find("endpoint")!=std::string::npos,"remaining route within .5 metre must finish without movement or Confirm");
    NavigationFollower interaction;
    f=frame();f.interaction_available=true;
    out=interaction.start(Mode::Automatic,f);
    require(out.mode==Mode::Off&&!out.movement&&speech(out).find("Interaction available")!=std::string::npos,"native interaction availability must stop before attempting Confirm");
    NavigationFollower wall;
    f=frame();f.path.points={{0,0,0},{200,0,0},{200,200,0},{0,200,0},{0,40,0}};
    checked_ground(f);
    out=wall.start(Mode::Automatic,f);
    require(out.mode==Mode::Automatic&&out.movement,"endpoint proximity through a long path must not claim arrival through a wall");
    NavigationFollower switched;switched.start(Mode::Automatic,frame());
    out=switched.start(Mode::Manual,frame(.1));
    require(out.mode==Mode::Manual&&out.stopped_auto&&!out.movement,"explicitly switching to manual must release automatic input");
    require(switched.stop().mode==Mode::Off&&!switched.stop().stopped_auto,"stopping manual or inactive mode must not touch native movement");
}
NavigationFrame at(double now,Vec3 position,std::vector<Vec3> points) {
    auto f=frame(now,position);f.path.points=std::move(points);checked_ground(f);return f;
}
NavigationFrame obstructed(double now,Vec3 position,double margin,bool penetrating=false,GroundLimit limit=GroundLimit::Obstruction) {
    // Verified ground ends 1 metre into the second leg, 3 metres along the route.
    auto f=frame(now,position);
    f.ground=GroundCoverage{1,{2,.25},{-200,100,0},3,false,limit,10};
    f.ground->penetrating_contact=penetrating;
    f.ground_stop_margin_metres=margin;
    return f;
}
void grazing_obstruction_holds_before_stopping() {
    NavigationFollower nav;
    require(nav.start(Mode::Automatic,frame()).movement.has_value(),"clear ground starts walking");
    auto out=nav.observe(obstructed(.1,{0,0,0},3.5));
    require(out.mode==Mode::Automatic&&!out.movement&&!out.stopped_auto&&out.speech.empty(),
        "a grazing contact inside the live braking margin holds input instead of stopping");
    out=nav.observe(obstructed(.6,{-30,0,0},3.5));
    require(out.mode==Mode::Automatic&&!out.movement&&!out.stopped_auto,"a player still coasting keeps the hold open");
    out=nav.observe(obstructed(1.2,{-30,0,0},1.5));
    require(out.mode==Mode::Automatic&&out.movement&&out.movement_ground_metres&&near(*out.movement_ground_metres,2.7-1.5),
        "at rest the shorter margin resumes walking and the speed limit keeps the fixed reserve");
    out=nav.observe(obstructed(1.5,{-60,0,0},1.5));
    require(out.mode==Mode::Automatic&&out.movement,"real progress after a hold keeps walking");
    out=nav.observe(obstructed(2,{-60,0,0},3));
    require(out.mode==Mode::Automatic&&!out.movement,"a later grazing contact holds again");
    out=nav.observe(obstructed(2.5,{-60,0,0},3));
    require(out.mode==Mode::Automatic&&!out.movement&&out.speech.empty(),"less than a second at rest keeps waiting for a replan");
    out=nav.observe(obstructed(3.01,{-60,0,0},3));
    require(out.mode==Mode::Off&&out.stopped_auto&&speech(out).find("ground ahead is blocked")!=std::string::npos,
        "a second at rest against the same obstruction announces the block");
    require(out.movement_ground_metres&&near(*out.movement_ground_metres,2.4),"the ground stop reports its remaining verified distance");

    NavigationFollower penetrating;penetrating.start(Mode::Automatic,frame());
    out=penetrating.observe(obstructed(.1,{0,0,0},3.5,true));
    require(out.mode==Mode::Off&&out.stopped_auto&&speech(out).find("ground ahead is blocked")!=std::string::npos,
        "a penetrating contact is a real block and stops at once");
    NavigationFollower surface;surface.start(Mode::Automatic,frame());
    out=surface.observe(obstructed(.1,{0,0,0},3.5,false,GroundLimit::Surface));
    require(out.mode==Mode::Off&&out.stopped_auto,"other ground limits keep stopping at the margin");
    NavigationFollower held_start;
    out=held_start.start(Mode::Automatic,obstructed(0,{0,0,0},3.5));
    require(out.mode==Mode::Off&&speech(out).find("ground ahead is blocked")!=std::string::npos&&
        speech(out).find("Automatic walking on")==std::string::npos,
        "starting at rest beside an obstruction reports the block instead of turning on");

    // Remaining distance dithering around the margin must not keep the walker silent.
    NavigationFollower dither;dither.start(Mode::Automatic,frame());
    out={};
    double stopped_at=-1;
    for(int i=1;i<=40&&stopped_at<0;++i) {
        const double now=i*.25;
        out=dither.observe(obstructed(now,{-30,0,0},i%2?2.71:2.69));
        if(out.mode==Mode::Off)stopped_at=now;
        else require(out.speech.empty(),"a dithering hold stays quiet until it stops");
    }
    require(stopped_at>0&&stopped_at<=1.25+1e-9&&speech(out).find("ground ahead is blocked")!=std::string::npos,
        "passing frames without progress do not restart the rest timer");

    // Slow drift beside the obstruction is capped.
    NavigationFollower drift;drift.start(Mode::Automatic,frame());
    stopped_at=-1;
    for(int i=1;i<=40&&stopped_at<0;++i) {
        const double now=i*.3;
        out=drift.observe(obstructed(now,{-12.*(i/3),0,0},3.5)); // 0.12 metres every 0.9 seconds.
        if(out.mode==Mode::Off)stopped_at=now;
        else require(out.speech.empty(),"a drifting hold stays quiet until the cap");
    }
    require(stopped_at>=3.3-1e-9&&stopped_at<=3.3+1e-9&&speech(out).find("ground ahead is blocked")!=std::string::npos,
        "movement restarts the rest timer, but the hold ends 3 seconds after it began");

    // Sideways sway on a moving base, with the remaining distance dithering at
    // the margin, is not progress toward the block; the hold cap still applies.
    for(const bool alternate:{true,false}) {
        NavigationFollower sway;sway.start(Mode::Automatic,frame());
        stopped_at=-1;
        for(int i=1;i<=40&&stopped_at<0;++i) {
            const double now=i*.25;
            const bool inside=alternate?i%2==1:i==1;
            out=sway.observe(obstructed(now,{-30,12.*(i%4),0},inside?2.71:2.69));
            if(out.mode==Mode::Off)stopped_at=now;
            else require(out.speech.empty(),"a swaying hold stays quiet until the cap");
        }
        require(stopped_at>0&&stopped_at<=.25+3+.25+1e-9&&speech(out).find("ground ahead is blocked")!=std::string::npos,
            "sideways movement cannot restart a hold beside the block");
    }

    // Hold frames count toward the ordinary blocked-progress timer.
    NavigationFollower timer;timer.start(Mode::Automatic,frame(0,{-30,0,0}));
    for(double now:{.25,.5,.75})timer.observe(obstructed(now,{-30,0,0},2.71));
    for(double now:{1.,1.25})require(timer.observe(obstructed(now,{-30,0,0},1)).replan==NavigationReplan::None,"passing frame before the timer");
    require(timer.observe(obstructed(1.5,{-30,0,0},1)).replan==NavigationReplan::Blocked,
        "a hold does not restart the blocked-progress timer");

    // stop() ends a hold, so a new walk starts a fresh one.
    NavigationFollower restart;restart.start(Mode::Automatic,frame());
    restart.observe(obstructed(.1,{0,0,0},3.5));
    out=restart.start(Mode::Automatic,frame(5));
    require(out.mode==Mode::Automatic&&out.movement,"a restart beside clear ground walks");
    out=restart.observe(obstructed(5.1,{0,0,0},3.5));
    require(out.mode==Mode::Automatic&&!out.movement&&out.speech.empty(),"a restart begins a new hold");

    // A walker settled where the verified ground only just exceeds the
    // margin would get no usable input; hold and announce the block.
    NavigationFollower settled;settled.start(Mode::Automatic,frame());
    out=settled.observe(obstructed(.25,{-145,0,0},1.5));
    require(out.mode==Mode::Automatic&&!out.movement,"no input is sent for less than a step of verified ground");
    out=settled.observe(obstructed(1.3,{-145,0,0},1.5));
    require(out.mode==Mode::Off&&speech(out).find("ground ahead is blocked")!=std::string::npos,
        "a settled walker hears the block within the hold");

    // The speed limit reserves the reaction distance the gate includes.
    NavigationFollower reserve;reserve.start(Mode::Automatic,frame());
    auto fast=obstructed(.25,{0,0,0},2);fast.ground_brake_reserve_metres=1.7;
    out=reserve.observe(fast);
    require(out.movement&&out.movement_ground_metres&&near(*out.movement_ground_metres,3-1.7),
        "the speed limit subtracts the reserve plus the speed-dependent reaction distance");
}
NavigationFrame stalled(NavigationFrame f,double stall) {f.stall_seconds=stall;return f;}
void stall_credit_edges() {
    // A floor-turn recheck passes the same frame again with a later stamp and
    // a larger stall; only the new 0.1 seconds is credited the second time.
    NavigationFollower turn;turn.start(Mode::Automatic,frame());
    require(turn.observe(stalled(frame(1.4),.3)).replan==NavigationReplan::None,"a stalled frame is not lost progress");
    require(turn.observe(stalled(frame(1.5),.4)).replan==NavigationReplan::None,"the turn recheck stall is credited");
    require(turn.observe(frame(1.85)).replan==NavigationReplan::None,"1.45 seconds outside checks is not yet blocked");
    auto out=turn.observe(frame(1.95));
    require(out.replan==NavigationReplan::Blocked&&out.blocked_progress&&std::abs(out.blocked_progress->seconds-1.55)<1e-9,
        "a re-observed frame credits each stalled interval once");

    // Checks of a second between frames do not count toward the hold cap,
    // even while sideways sway keeps restarting the rest timer.
    NavigationFollower hold;hold.start(Mode::Automatic,frame());
    require(!hold.observe(obstructed(.1,{-30,0,0},3.5)).movement,"a grazing contact holds input");
    for(int k=1;k<=12;++k) {
        out=hold.observe(stalled(obstructed(.1+1.25*k,{-30,12.*(k%2),0},3.5),1));
        if(k<12)require(out.mode==Mode::Automatic&&out.speech.empty(),"check time is not time in the hold");
    }
    require(out.mode==Mode::Off&&speech(out).find("ground ahead is blocked")!=std::string::npos,
        "the hold still ends after three seconds outside the checks");

    // A verified end that moves a metre or more is a different obstruction:
    // the hold and its rest timer start again.
    NavigationFollower moved;moved.start(Mode::Automatic,frame());
    require(!moved.observe(obstructed(.1,{-30,0,0},3.5)).movement,"a grazing contact holds input");
    auto further=obstructed(.6,{-30,0,0},2.71);
    further.ground=GroundCoverage{1,{2,.5},{-200,200,0},4,false,GroundLimit::Obstruction,10};
    require(moved.observe(further).movement.has_value(),"a metre more of verified ground walks on");
    out=moved.observe(obstructed(1.2,{-30,0,0},3.5));
    require(out.mode==Mode::Automatic&&!out.movement&&out.speech.empty(),"a new obstruction point starts a new hold");
}
void real_block_under_repeated_checks() {
    // Each frame carries a 2-second check and 0.25 s of game time. A player
    // who cannot move still hears about it within the 8-second wall cap.
    NavigationFollower stuck;stuck.start(Mode::Automatic,frame());
    double blocked_at=-1,stopped_at=-1;
    for(int k=1;k<=20&&stopped_at<0;++k) {
        const double now=2.25*k;
        const auto out=stuck.observe(stalled(frame(now),2));
        if(out.replan==NavigationReplan::Blocked&&blocked_at<0)blocked_at=now;
        if(out.mode==Mode::Off)stopped_at=now;
    }
    require(blocked_at>0&&blocked_at<=8+2.25+1e-9,"a real block under long checks replans within the wall cap");
    require(stopped_at>0&&stopped_at-blocked_at<=8+2.25+1e-9,"its retry stops within the wall cap as well");

    // The Olderion pattern: 1.9-second checks every 0.25 s of game time. A
    // slow walker gaining 0.1 m only every second frame never reaches it.
    NavigationFollower slow;slow.start(Mode::Automatic,frame());
    for(int k=1;k<=28;++k) {
        const auto out=slow.observe(stalled(frame(2.15*k,{-5.*k,0,0}),1.9));
        require(out.mode==Mode::Automatic&&out.replan==NavigationReplan::None,"a moving walker under long checks is not blocked");
    }
}
void held_beacon_corner() {
    auto f=frame();
    f.check_route_turns=true;f.use_beacon=true;
    NavigationFollower nav;
    require(nav.start(Mode::Automatic,f).beacon.has_value(),"start cue to first corner");
    f.sample_seconds=.1;f.position={-196.,0.,0.};
    require(nav.observe(f).floor_turn_waypoint==2,"check turn before changing direction");
    f.hold_floor_turn=true;
    const auto held=nav.observe(f);
    require(held.beacon&&near(held.beacon->azimuth_degrees,-90.)&&held.speech.empty(),
        "keep the current cue instead of reading a zero-metre turn");
    require(!held.movement||held.movement->y==0,"the cue cannot turn the walker early");

    auto ladder=frame();
    ladder.use_beacon=true;ladder.arrival_metres=.03;ladder.path.points={{0,0,0},{100,0,0}};
    checked_ground(ladder);
    require(nav.start(Mode::Automatic,ladder).beacon.has_value(),"ladder has a usable starting cue");
    ladder.sample_seconds=.15;ladder.position={96.,0.,0.};
    const auto approaching=nav.observe(ladder);
    require(approaching.mode==Mode::Automatic&&approaching.speech.empty()&&!approaching.reached_target,
        "do not say zero metres or declare arrival before the ladder");
    ladder.position.x=98.;ladder.sample_seconds=.2;ladder.arrival_message="Hold Down to climb down.";
    const auto reached=nav.observe(ladder);
    require(reached.reached_target&&speech(reached)==ladder.arrival_message,"keep the real climb instruction");
}
void failed_floor_turn_renews_expired_proof() {
    NavigationFollower nav;
    auto approach=frame();
    approach.check_route_turns=true;
    require(nav.start(Mode::Automatic,approach).movement.has_value(),"the verified approach starts walking");

    auto turn=frame(.2,{-195,0,0});
    turn.check_route_turns=true;
    require(nav.observe(turn).floor_turn_waypoint!=0,"the follower requests a check before the turn");

    turn.hold_floor_turn=true;
    turn.sample_seconds+=2.;
    turn.stall_seconds=2.;
    const auto renewal=nav.observe(turn);
    require(renewal.mode==Mode::Automatic&&renewal.replan==NavigationReplan::GroundHorizon&&!renewal.movement,
        "a slow failed turn check requests a fresh proof without using an expired route");

    auto fresh=frame(2.21,turn.position);
    fresh.path.points={turn.position,{-200,400,0}};
    checked_ground(fresh);
    fresh.ground_replanned=true;
    require(nav.observe(fresh).movement.has_value(),"auto-walk resumes after a fresh route is verified");
}
void own_ground_check_is_not_lost_progress() {
    // The mod's own ground check can hold the game thread for seconds; the
    // reader reports that time as stall_seconds before the frame's stamp.
    for(const double stall:{2.,0.}) {
        NavigationFollower nav;
        require(nav.start(Mode::Automatic,frame()).movement.has_value(),"clear ground starts walking");
        nav.observe(frame(.25,{-20,0,0}));nav.observe(frame(.5,{-40,0,0}));
        auto out=nav.observe(stalled(frame(2.6,{-45,0,0}),stall));
        if(stall>0) require(out.mode==Mode::Automatic&&out.replan==NavigationReplan::None&&out.movement,
            "time spent in the mod's own ground check is not time without progress");
        else require(out.mode==Mode::Automatic&&out.replan==NavigationReplan::Blocked,
            "two seconds without progress still asks for a route from the actual position");
        out=nav.observe(stalled(frame(4.7,{-45,0,0}),stall));
        if(stall>0) require(out.mode==Mode::Automatic&&out.replan==NavigationReplan::None&&out.movement,
            "a second long ground check does not stop the walk");
        else require(out.mode==Mode::Off&&speech(out).find("Route is blocked")!=std::string::npos,
            "a real blockage still stops after its retry");
    }
    NavigationFollower held;held.start(Mode::Automatic,frame());
    require(!held.observe(obstructed(.1,{0,0,0},3.5)).movement,"a grazing contact holds input");
    auto out=held.observe(stalled(obstructed(2.6,{0,0,0},3.5),2.4));
    require(out.mode==Mode::Automatic&&!out.movement&&out.speech.empty(),
        "the hold does not count the mod's own check as time at rest");
    for(const double bad:{-1.,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}) {
        NavigationFollower invalid;invalid.start(Mode::Automatic,frame());
        require(invalid.observe(stalled(frame(2),bad)).mode==Mode::Off,"an unusable stall time cannot pause the timers");
    }
    NavigationFollower clamped;clamped.start(Mode::Automatic,frame());
    require(clamped.observe(stalled(frame(2),10)).replan==NavigationReplan::None,"a stall covers the time since the last frame");
    out=clamped.observe(frame(3.6));
    require(out.replan==NavigationReplan::Blocked&&out.blocked_progress&&std::abs(out.blocked_progress->seconds-1.6)<1e-9,
        "a stall longer than the time since the last frame credits only that time");
}
void surface_following_corridor_and_progress() {
    auto pending=frame();pending.ground->requires_surface=true;NavigationFollower unfinished;
    require(unfinished.start(Mode::Automatic,pending).mode==Mode::Off,"coarse slope relaxation is not sufficient proof for automatic movement");
    // A native straight segment can cut above flat terrain before the ramp's
    // foot. Supply a verified surface-mode prefix to test its consumer; the
    // planner's terrain/anchor probes are covered by ground_coverage_tests.
    const auto surface=[](double rise,double metres,bool complete=false){
        auto f=at(0,{0,0,0},{{0,0,0},{4000,0,rise}});
        const auto total=std::hypot(4000.,rise)/100;
        const double t=complete?1.:metres/total;
        f.ground=GroundCoverage{1,{1,t},{4000*t,0,rise*t},complete?total:metres,complete,
            complete?GroundLimit::None:GroundLimit::Horizon,100,true};
        return f;
    };
    NavigationFollower corridor;auto f=surface(3700,12);
    require(corridor.start(Mode::Automatic,f).mode==Mode::Automatic,"surface coverage must authorize the ordinary walking start");
    f.position={300,0,0};f.sample_seconds=.24;
    const auto walking=corridor.observe(f);
    require(walking.mode==Mode::Automatic&&walking.movement,"ground below the native chord must remain inside its XY walking corridor");
    f.position.y=250;f.sample_seconds=.25;
    const auto off_route=corridor.observe(f);
    require(off_route.replan==NavigationReplan::OffRoute&&!off_route.movement,
        "leaving the horizontal corridor requests a new path before any further movement");

    NavigationFollower progress;f=surface(2000,4.5);
    f.ground->limit=GroundLimit::Projection;
    require(progress.start(Mode::Automatic,f).mode==Mode::Automatic,"the prefix initially exceeds the stopping margin");
    f.position={300,0,0};f.sample_seconds=.24;
    const auto stopped=progress.observe(f);
    require(stopped.mode==Mode::Off&&!stopped.movement,"surface progress follows XY so lower ground cannot reuse an already consumed prefix");
    require(stopped.stopped_for_projection,"a consumed projected prefix can be planned again from the current feet");

    NavigationFollower override;f=surface(2000,4.5);
    f.ground->limit=GroundLimit::Projection;
    require(override.start(Mode::Automatic,f).mode==Mode::Automatic,"movement override starts on a checked prefix");
    f.position={300,0,0};f.sample_seconds=.24;f.manual_input=true;
    const auto cancelled=override.observe(f);
    require(cancelled.stopped_auto&&!cancelled.stopped_for_projection,"player movement cancels without requesting a ground recheck");

    NavigationFollower braking;f=surface(2000,12);f.ground_stop_margin_metres=6;
    require(braking.start(Mode::Automatic,f).mode==Mode::Automatic,"the surface prefix initially exceeds the physical braking margin");
    f.position={500,0,0};f.sample_seconds=.4;
    const auto renewal=braking.observe(f);
    require(renewal.mode==Mode::Automatic&&renewal.replan==NavigationReplan::GroundHorizon&&!renewal.movement,
        "the end of a checked horizon must request new ground without moving beyond the braking margin");
    auto exhausted=braking;
    f.ground_replanned=true;
    require(exhausted.observe(f).mode==Mode::Off,
        "a rising native chord cannot overstate verified ground or retry a failed refresh indefinitely");

    auto fresh=surface(0,12);fresh.position=f.position;fresh.path.points={{500,0,0},{4500,0,0}};
    fresh.ground->end_point={1700,0,0};fresh.path_id=2;fresh.ground->path_id=2;
    fresh.ground_stop_margin_metres=f.ground_stop_margin_metres;
    fresh.sample_seconds=fresh.path_sample_seconds=f.sample_seconds;
    fresh.ground_replanned=true;
    require(braking.observe(fresh).movement.has_value(),"a fresh verified horizon must permit movement again");

    NavigationFollower floor;f=surface(2000,0,true);floor.start(Mode::Automatic,f);
    f.position={4000,0,0};f.sample_seconds=.24;
    const auto wrong_floor=floor.observe(f);
    require(speech(wrong_floor).find("endpoint reached")==std::string::npos,"matching endpoint XY on a different floor is not arrival");

    const auto policy=walking_ground_policy(1300,1300,2600,100);
    require(policy.has_value(),"the retained live walking/braking values need a surface lookahead");
    auto budget=policy->budget;budget.walkable_slope_degrees=44.765083;
    const auto fine=surface_following_budget(budget);
    require(fine.has_value(),"known native limits must produce a fine surface policy");
    auto long_path=at(0,{0,0,0},{{0,0,0},{100000,0,50000}}).path;
    const auto funded=surface_window_budget(long_path,*fine);
    GroundProbe terrain{[](Vec3,Vec3)->std::optional<bool>{return false;},[](Vec3 p)->std::optional<Vec3>{return Vec3{p.x,p.y,0};}};
    const auto checked=funded?plan_ground_coverage(long_path,7,*funded,terrain):std::nullopt;
    require(checked&&checked->limit==GroundLimit::Horizon&&checked->follow_surface&&
        checked->end_point.x/100>=budget.horizon_metres-1e-6,
        "fine lookahead must cover the physical XY horizon even when the native chord rises over flat terrain");
}
bool interrupting(const NavigationUpdate& out) {return !out.speech.empty()&&out.speech.front().interrupt;}
void chatter_and_turns() {
    constexpr double pi=3.14159265358979323846;
    // Review probe P1: straight route at an octant boundary with +-3 cm sway,
    // replanned from the player every .25 s for 10 s.
    const double a=22.5*pi/180;
    const Vec3 corner{1000*std::cos(a),1000*std::sin(a),0},end{corner.x,corner.y+800,0};
    NavigationFollower sway;
    auto out=sway.start(Mode::Manual,at(0,{0,0,0},{{0,0,0},corner,end}));
    require(out.mode==Mode::Manual&&!out.speech.empty(),"sway probe must start guidance");
    int announcements=0;
    for(int i=1;i<=40;++i) {
        const double drift=i%2?3.:-3.,along=i*20.;
        const Vec3 p{along*std::cos(a)-drift*std::sin(a),along*std::sin(a)+drift*std::cos(a),0};
        out=sway.observe(at(i*.25,p,{p,corner,end}));
        require(out.mode==Mode::Manual,"sway probe must keep guidance active");
        if(!out.speech.empty())++announcements;
    }
    require(announcements==0,"fresh replans and lateral sway must not re-announce an unchanged route");

    // A true 90-degree corner is announced in the frame it is reached, interrupting.
    NavigationFollower turn;
    turn.start(Mode::Manual,at(0,{0,0,0},{{0,0,0},{300,0,0},{300,300,0}}));
    out=turn.observe(at(.25,{250,0,0},{{250,0,0},{300,0,0},{300,300,0}}));
    require(out.speech.empty(),"approaching a corner must not announce distance updates");
    out=turn.observe(at(.5,{302,4,0},{{302,4,0},{300,300,0}}));
    require(speech(out).find("up")!=std::string::npos&&interrupting(out),"passing a real corner must announce the next leg immediately");

    // Short legs: every corner still produces its own immediate turn.
    NavigationFollower zigzag;
    const std::vector<Vec3> zig={{0,0,0},{60,0,0},{60,60,0},{120,60,0},{120,120,0}};
    zigzag.start(Mode::Manual,at(0,{0,0,0},zig));
    int turns=0;
    for(std::size_t i=1;i+1<zig.size();++i) {
        const Vec3 p{zig[i].x+(zig[i+1].x-zig[i].x)*.1,zig[i].y+(zig[i+1].y-zig[i].y)*.1,0};
        std::vector<Vec3> remaining={p};remaining.insert(remaining.end(),zig.begin()+static_cast<long long>(i)+1,zig.end());
        out=zigzag.observe(at(.1*static_cast<double>(i),p,remaining));
        if(interrupting(out))++turns;
    }
    require(turns==3,"short consecutive legs must each announce their turn without a cooldown");

    // Camera orientation: one quiet update after a clear 90-degree change.
    NavigationFollower camera;
    camera.start(Mode::Manual,at(0,{0,0,0},{{0,0,0},{2000,0,0}}));
    int updates=0;bool quiet=true;
    for(int i=1;i<=20;++i) {
        auto f=at(i*.25,{i*5.,0,0},{{i*5.,0,0},{2000,0,0}});
        if(i>=4){f.path.right={0,1,0};f.path.up={-1,0,0};}
        out=camera.observe(f);
        if(!out.speech.empty()){++updates;quiet=quiet&&!out.speech.front().interrupt;}
    }
    require(updates==1&&quiet,"a clear camera orientation change must update guidance once, without interrupting");

    // Small endpoint movement is not a new instruction; explicit status still repeats.
    NavigationFollower endpoint;
    endpoint.start(Mode::Manual,at(0,{0,0,0},{{0,0,0},{2000,0,0}}));
    out=endpoint.observe(at(.25,{5,0,0},{{5,0,0},{2030,20,0}}));
    require(out.speech.empty(),"sub-metre endpoint jitter must not re-announce");
    out=endpoint.observe(at(.5,{10,0,0},{{10,0,0},{2030,20,0}}),true);
    require(speech(out).find("right")!=std::string::npos&&interrupting(out),"explicit status must always repeat guidance");
}
void manual_without_ground_proof() {
    // Stairs, a vertical leg and a 60 m route: valid for manual guidance only.
    const std::vector<Vec3> stairs={{0,0,0},{100,0,0},{100,0,60},{100,3000,60},{100,6000,400}};
    auto f=at(0,{0,0,0},stairs);f.walking_path=false;
    NavigationFollower manual;
    auto out=manual.start(Mode::Manual,f);
    require(out.mode==Mode::Manual&&!out.movement,"manual guidance must not require the automatic ground proof");
    f=at(.25,{50,0,0},{{50,0,0},{100,0,0},{100,0,60},{100,3000,60},{100,6000,400}});f.walking_path=false;
    require(manual.observe(f).mode==Mode::Manual,"manual guidance must continue on a fresh complete path without ground proof");
    f=at(.5,{100,1,0},{{100,1,0},{100,0,60},{100,3000,60},{100,6000,400}});f.walking_path=false;
    out=manual.observe(f);
    require(out.mode==Mode::Manual&&speech(out).find("higher ground")!=std::string::npos,"manual guidance must speak a vertical leg as higher ground");

    NavigationFollower automatic;
    f=at(0,{0,0,0},stairs);f.walking_path=true;
    require(automatic.start(Mode::Automatic,f).mode==Mode::Off,"automatic walking must still reject vertical legs");
    f.walking_path=false;f.path.points={{0,0,0},{300,0,0}};
    require(automatic.start(Mode::Automatic,f).mode==Mode::Off,"automatic walking must still require the ground proof");

    for(int guard=0;guard<6;++guard) {
        NavigationFollower s;
        f=at(0,{0,0,0},stairs);f.walking_path=false;
        if(guard==0)f.path.valid=false;
        if(guard==1)f.path.partial=true;
        if(guard==2)f.path.points[2].z=std::numeric_limits<double>::quiet_NaN();
        if(guard==3)f.path_sample_seconds=1;
        if(guard==4)f.path.points={{900,0,0},{1200,0,0}};
        if(guard==5)f.world.clear();
        require(s.start(Mode::Manual,f).mode==Mode::Off,"manual guidance must still reject invalid, partial, nonfinite, stale, distant or contextless paths");
    }
    NavigationFollower stale;f=at(0,{0,0,0},stairs);f.walking_path=false;stale.start(Mode::Manual,f);
    f=at(.7,{0,0,0},stairs);f.path_sample_seconds=0;f.walking_path=false;
    require(stale.observe(f).mode==Mode::Off,"manual guidance must stop on a stale path");
}
void mog_tag_chase() {
    const auto moving=[](double time,double x) {
        auto f=at(time,{0,0,0},{{0,0,0},{x,0,0}});
        f.target_label="Moogle 2";f.mog_tag=f.use_beacon=true;
        return f;
    };
    for(auto mode:{Mode::Manual,Mode::Automatic}) {
        NavigationFollower nav;
        {
            NavigationFollower intercept;
            auto f=moving(0.,500.);
            f.mog_crossing=true;
            auto start=intercept.start(mode,f);
            require(start.beacon&&start.mode==mode,"later rounds guide to the selected crossing");
            f.sample_seconds=.2;f.activation_reached=true;
            const auto wait=intercept.observe(f);
            require(wait.mode==mode&&!wait.movement&&!wait.beacon&&speech(wait)=="Wait here for the tag prompt."
                &&intercept.observe(f).speech.empty(),"wait quietly at the crossing without a premature tag cue");
            f.interaction_available=true;
            require(speech(intercept.observe(f))=="Tag now.","only the native prompt authorizes tagging");
            f.interaction_available=false;
            require(intercept.observe(f).speech.empty(),"continue waiting after a missed pass");
            f.interaction_available=true;
            require(speech(intercept.observe(f))=="Tag now.","announce the next pass");
            f.target_available=false;
            require(intercept.observe(f).mode==Mode::Off,"catch or timeout ends the intercept");
        }
        const auto first=nav.start(mode,moving(0,400));
        require(first.mode==mode&&first.beacon&&first.beacon->mog_tag&&
            near(first.beacon->azimuth_degrees,90)&&near(first.beacon->remaining_metres,4),
            "a chase starts with the live route");
        auto turned=nav.observe(moving(.1,-200));
        require(turned.beacon&&near(turned.beacon->azimuth_degrees,-90)&&near(turned.beacon->remaining_metres,2)
            &&(mode==Mode::Automatic?turned.movement&&turned.movement->x<0:!turned.movement),
            "a reversing moogle turns both beacons and only automatic movement");
        auto near_end=moving(.2,-30);
        auto waiting=nav.observe(near_end);
        require(waiting.mode==mode&&!waiting.movement&&!waiting.reached_target&&
            speech(waiting).find("Near the moogle")!=std::string::npos&&nav.observe(near_end).speech.empty(),
            "the reachable end of a walkway is not a catch or a repeating announcement");
        auto prompt=moving(.3,-30);prompt.path={};prompt.ground.reset();prompt.interaction_available=true;
        auto tag=nav.observe(prompt);
        require(tag.mode==mode&&!tag.movement&&!tag.beacon&&!tag.reached_target&&!nav.leg()&&
            speech(tag)=="Tag now."&&nav.observe(prompt).speech.empty(),
            "offer one tag cue, clear stale movement and wait without pressing interact");
        auto lost=moving(1,210);lost.path={};lost.ground.reset();lost.route_unavailable_reason="No complete route.";
        auto held=nav.observe(lost);
        require(held.mode==mode&&!held.beacon&&!held.movement,"stay armed without following a lost route");
        prompt.sample_seconds=1.1;
        require(speech(nav.observe(prompt))=="Tag now.","a new prompt takes priority even between route samples");
        const auto resumed=nav.observe(moving(2,300));
        require(resumed.mode==mode&&resumed.beacon&&near(resumed.beacon->azimuth_degrees,90)
            &&(resumed.movement.has_value()==(mode==Mode::Automatic)),"resume after a missed tag");
        prompt.sample_seconds=3;
        require(nav.observe(prompt).speech.size()==1,"a second chance can be announced");
        prompt.target_available=false;
        auto done=nav.observe(prompt);
        require(done.mode==Mode::Off&&speech(done)=="Moogle chase ended."&&!done.beacon&&!done.movement&&!done.reached_target&&
            nav.observe(moving(4,200)).mode==Mode::Off,"a retired moogle ends the chase and cannot rearm it");
        prompt.target_available=true;
        const auto in_reach=nav.start(mode,prompt);
        require(in_reach.mode==mode&&speech(in_reach).starts_with("Tag now.")&&nav.toggle(mode,{}).mode==Mode::Off,
            "chasing can start and be cancelled in reach");
        nav.start(mode,moving(5,300));
        auto other=moving(5.1,200);other.target="other";
        require(nav.observe(other).mode==Mode::Off,"never switch to a different moogle");
        nav.start(mode,moving(6,300));
        auto changed=moving(6.1,250);changed.mog_tag=false;
        require(nav.observe(changed).mode==Mode::Off,"a retired event cannot inherit the chase");
    }
    NavigationFollower nav;
    auto bridge=obstructed(0,{0,0,0},3.5,false,GroundLimit::Surface);
    bridge.mog_tag=bridge.use_beacon=true;
    auto hold=nav.start(Mode::Automatic,bridge);
    require(hold.mode==Mode::Automatic&&hold.beacon&&!hold.movement,"brake at a short bridge approach without dropping the cue");
    auto missing=moving(.1,500);missing.ground.reset();
    require(!nav.observe(missing).movement&&nav.observe(moving(.2,500)).movement,
        "resume only after recovering proof of ground");
    auto f=moving(0,200);nav.start(Mode::Automatic,f);
    f.interaction_available=f.manual_input=true;
    require(nav.observe(f).mode==Mode::Off,"player input takes precedence over a tag opportunity");
    require(route_beacon_interval_ms(2,true)<route_beacon_interval_ms(20,true)&&
        route_beacon_interval_ms(20,true)<route_beacon_interval_ms(20)&&
        haptic_interval_ms(0,true)>270&&haptic_interval_ms(2,true)<haptic_interval_ms(20,true)&&
        haptic_interval_ms(20,true)<haptic_interval_ms(20),"faster chase cadence keeps haptic pairs distinct");
}
void active_target_following() {
    NavigationFollower unavailable;
    auto f=frame();f.target_available=false;
    auto out=unavailable.start(Mode::Manual,f);
    require(out.mode==Mode::Off&&speech(out).find("Target is no longer available")!=std::string::npos,
        "an inactive or unloaded target must revoke its old route instead of following a frozen point");
    NavigationFollower moving;
    require(moving.start(Mode::Manual,frame()).mode==Mode::Manual,"an available area target must start guidance");
    f=at(.2,{0,0,0},{{0,0,0},{0,800,0}});
    out=moving.observe(f);
    require(out.mode==Mode::Manual,"a live target's changed position must remain followable without a visibility transition");
    f=at(.3,{0,0,0},{{0,0,0},{0,800,0}});f.target_available=false;f.interaction_available=true;
    out=moving.observe(f);
    require(out.mode==Mode::Off&&speech(out).find("Interaction available")==std::string::npos,
        "old interaction data must not keep an unavailable target alive");
    NavigationFollower prompt;f=frame();f.interaction_available=true;
    out=prompt.start(Mode::Manual,f);
    require(out.mode==Mode::Off&&speech(out).find("Interaction available")!=std::string::npos,
        "a native nearby prompt on an available area target must be respected");
    NavigationFollower moved;moved.start(Mode::Manual,frame());f=frame(.1);f.world="field-2";
    require(moved.observe(f).mode==Mode::Off,"an area target from another world must not be followed");
    NavigationFollower retarget;retarget.start(Mode::Automatic,frame());f=frame(.1);f.target="target-2";
    require(retarget.observe(f).mode==Mode::Off,"a different selection must not reuse the previous route");
}
void native_route_failure_feedback() {
    NavigationFollower nav;auto f=frame();f.path.valid=false;
    f.route_unavailable_reason="The game returned no complete walking path to this target.";
    const auto out=nav.start(Mode::Manual,f);
    require(out.mode==Mode::Off&&speech(out).find(f.route_unavailable_reason)!=std::string::npos,
        "a captured native path failure must be spoken instead of collapsing every cause to no path");
}
void verified_capsule_routes() {
    GroundProbe physical;
    physical.project=[](Vec3 sample)->std::optional<Vec3> {
        // A 1:2 ramp and an unwalkable drop farther ahead.
        const auto height=sample.x>=800?-300.:std::clamp((sample.x-200)*.5,0.,100.);
        return Vec3{sample.x,sample.y,height};
    };
    physical.blocked=[](Vec3 a,Vec3 b)->std::optional<bool> {
        return a.x<480&&b.x>320&&std::max(a.y,b.y)>120.;
    };
    require(!checked_walking_leg({0,0,0},{700,250,100},100,.71,physical),
        "a walkable bake must not excuse a swept capsule hitting a wall");
    const auto first=checked_walking_leg({0,0,0},{520,0,100},100,.71,physical);
    const auto corner=first?checked_walking_leg(*first,{700,250,100},100,.71,physical):std::nullopt;
    require(corner&&corner->x==700&&corner->y==250&&corner->z==100,
        "two clear capsule legs must take the ramp around the wall");
    require(!checked_walking_leg(*corner,{850,250,100},100,.71,physical),
        "a floor query must not bridge a drop");
    GroundProbe stair{
        [](Vec3,Vec3)->std::optional<bool>{return false;},
        [](Vec3 p)->std::optional<Vec3>{p.z=p.x>=40?35:0;return p;},.45};
    require(!checked_walking_leg({0,0,0},{80,0,35},100,.71,stair),"a steep step needs an identified native stair");
    stair.native_step=[](Vec3 a,Vec3 b){return a.x<40&&b.x>=40;};
    require(checked_walking_leg({0,0,0},{80,0,35},100,.71,stair).has_value(),
        "the audited stair can use the verified character step height");
    stair.blocked=[](Vec3 a,Vec3 b)->std::optional<bool>{return a.x<40&&b.x>=40;};
    require(!checked_walking_leg({0,0,0},{80,0,35},100,.71,stair),"the stair still requires a clear capsule sweep");
    physical.project=[](Vec3 p)->std::optional<Vec3> {p.y+=3;return p;};
    require(!checked_walking_leg({0,0,0},{40,0,0},100,.71,physical),
        "the floor proof must match the requested XY trace");

    WalkingLegProgress progress;
    GroundProbe sliced;
    sliced.project=[](Vec3 point)->std::optional<Vec3>{return point;};
    sliced.blocked=[](Vec3,Vec3 end)->std::optional<bool>{
        return end.x<=40?std::optional<bool>{false}:std::nullopt;
    };
    require(!checked_walking_leg({0,0,0},{80,0,0},100,.71,sliced,&progress)&&progress.feet.x==40,
        "an interrupted leg may retain only the swept prefix");
    sliced.blocked=[](Vec3 start,Vec3 end)->std::optional<bool>{
        require(start.x>=40,"resuming a leg must start at the last swept pose");
        return end.x>=80;
    };
    require(!checked_walking_leg({0,0,0},{80,0,0},100,.71,sliced,&progress)&&progress.feet.x==60,
        "resuming a leg must still reject a wall beyond the verified prefix");
}
void nearby_target_does_not_require_a_route() {
    auto f=frame();
    f.interaction_available=true;f.path.valid=false;f.ground.reset();
    f.route_unavailable_reason="The player's walking surface is unavailable.";
    for(const auto mode:{Mode::Manual,Mode::Automatic}) {
        NavigationFollower nav;
        const auto out=nav.start(mode,f);
        require(!out.movement&&out.mode==Mode::Off&&speech(out).find("Interaction available")!=std::string::npos,
            "native interaction must end navigation even when the target centre cannot be routed");
    }
}
void walking_path_around_a_town_building() {
    const Vec3 entrance{100,200,0},door{1050,200,0};
    const std::array approaches{door};
    bool closed=false;
    const GroundProbe floor{
        [&](Vec3 a,Vec3 b)->std::optional<bool> {
            return std::min(a.x,b.x)<760&&std::max(a.x,b.x)>350&&
                (closed||std::min(a.y,b.y)<480);
        },
        [](Vec3 p)->std::optional<Vec3> {
            return p.x>=0&&p.x<=1200&&p.y>=0&&p.y<=800?std::optional{p}:std::nullopt;
        }};
    const auto walk=[&](Vec3 from,Vec3 to){return checked_walking_leg(from,to,100.,.71,floor);};
    const auto at_door=[&](Vec3 feet){return std::hypot(feet.x-door.x,feet.y-door.y)<=1.;};
    require(!walk(entrance,door),"the direct approach crosses the building");
    const auto route=checked_walking_path(entrance,approaches,80.,160,walk,at_door);
    require(route&&route->size()>2&&at_door(route->back()),
        "the buffer must find the door around the building from the entrance");
    for(std::size_t i=1;i<route->size();++i)
        require(walk((*route)[i-1],(*route)[i]).has_value(),"every leg needs its own walking proof");
    closed=true;
    require(!checked_walking_path(entrance,approaches,80.,160,walk,at_door),
        "a door beyond a solid wall has no walking approach");
}
void capsule_route_renewal_keeps_the_turn() {
    const std::vector<Vec3> points{{0,0,0},{300,0,0},{300,600,0}};
    NavigationFollower nav;
    require(nav.start(Mode::Manual,at(0,{0,0,0},points)).mode==Mode::Manual,
        "the original route must be accepted");
    require(nav.observe(at(.3,{299,0,0},points)).mode==Mode::Manual,
        "the player can advance past the turn when only the proof time changes");
    const auto next=nav.leg();
    require(next&&next->second.y==600,"the next waypoint must be the destination after the turn");
    require(nav.observe(at(.6,{300,200,0},points)).mode==Mode::Manual,
        "a renewed route must remain valid after leaving its original start");
}
void slow_progress_into_a_narrow_interaction() {
    const std::vector<Vec3> path{{285,0,0},{300,0,0}};
    auto f=at(0,{285,0,0},path);f.arrival_metres=.03;
    NavigationFollower nav;
    require(nav.start(Mode::Automatic,f).mode==Mode::Automatic,
        "the short verified approach must start");
    f=at(1.6,{285.4,0,0},path);f.arrival_metres=.03;
    require(nav.observe(f).mode==Mode::Automatic,
        "sub-centimetre progress toward a close native interaction must continue");
    f=at(3.2,{285.4,1,0},path);f.arrival_metres=.03;
    const auto stalled=nav.observe(f);
    require(stalled.mode==Mode::Automatic&&stalled.replan==NavigationReplan::Blocked&&!stalled.movement,
        "sideways movement alone cannot reset the close-approach stall timer");
}
void reroute_from_live_position() {
    NavigationFollower manual;
    manual.start(Mode::Manual,frame());
    auto f=frame(.1,{75,320,0});
    auto update=manual.observe(f);
    require(update.mode==Mode::Manual&&update.replan==NavigationReplan::OffRoute&&!update.movement,
        "manual deviation must keep the target and ask for an immediate fresh route");
    require(manual.target()==f.target,"rerouting must retain the chosen target");
    f.path.valid=false;
    f.route_unavailable_reason="A clear walking approach for the player could not be verified.";
    update=manual.observe(f);
    require(update.mode==Mode::Manual&&!update.movement&&speech(update).find("Waiting for a walking route")!=std::string::npos,
        "a temporary route query failure holds guidance with feedback");
    f.sample_seconds=.2;
    require(manual.observe(f).speech.empty(),"a waiting route must not repeat its message each tick");
    f=at(.3,{0,370,0},{{0,370,0},{-200,400,0}});
    f.path_id=2;
    update=manual.observe(f);
    require(update.mode==Mode::Manual&&!update.movement&&speech(update).find("left 2 metres")!=std::string::npos,
        "guidance resumes from the new live position");
    f.field_eligible=false;
    require(manual.observe(f).mode==Mode::Off,"an ineligible field frame cannot drive guidance");

    NavigationFollower suspended;
    f=frame();f.use_beacon=true;
    suspended.start(Mode::Manual,f);
    suspended.pause();
    require(suspended.mode()==Mode::Manual&&!suspended.leg()&&
        suspended.target()==f.target,"a temporary interruption silences guidance and retains the selected target");
    f=at(2.0,{0,370,0},{{0,370,0},{-200,400,0}});
    require(speech(suspended.observe(f)).find("left 2 metres")!=std::string::npos,
        "resuming uses a new route from the position where field control returned");
    suspended.pause();
    f.world="another-world";
    require(suspended.observe(f).mode==Mode::Off,"a temporary pause cannot allow guidance into a different world");

    NavigationFollower refreshed_manual;
    refreshed_manual.start(Mode::Manual,at(0,{0,0,0},{{0,0,0},{1500,0,0}}));
    f=at(.25,{25,100,0},{{25,100,0},{1500,0,0}});f.path_id=2;
    require(refreshed_manual.observe(f).speech.empty(),"a small shift on the route must stay quiet");
    f=at(.5,{25,320,0},{{25,320,0},{1500,0,0}});f.path_id=3;
    update=refreshed_manual.observe(f);
    require(update.mode==Mode::Manual&&interrupting(update),
        "a significant deviation must speak fresh guidance even if a periodic replan already refreshed the same endpoint");
    f=at(.75,{25,323,0},{{25,323,0},{1500,0,0}});f.path_id=4;
    require(refreshed_manual.observe(f).speech.empty(),"the new spoken route must not repeat for small shifts");

    NavigationFollower automatic;
    automatic.start(Mode::Automatic,frame());
    automatic.pause();
    require(automatic.mode()==Mode::Automatic&&!automatic.leg(),
        "a pause keeps the automatic request without an active walking leg");
    f=frame(.25,{-35,0,0});f.path.valid=false;f.route_unavailable_reason="No complete route.";
    update=automatic.observe(f);
    require(update.mode==Mode::Automatic&&!update.movement,
        "losing the current route must stop pulses while retaining the automatic request");
    f=at(2.0,{-35,0,0},{{-35,0,0},{-200,0,0},{-200,400,0}});f.path_id=2;f.ground->path_id=2;
    update=automatic.observe(f);
    require(update.mode==Mode::Automatic&&update.movement,
        "valid recovery can resume after the ordinary no-progress timeout");
    f.manual_input=true;
    require(automatic.observe(f).mode==Mode::Off,"genuine movement must still take over after a replan");
}
void target_read_failure_feedback() {
    NavigationFollower nav;auto f=frame();nav.start(Mode::Automatic,f);
    f=frame(.1);f.target_available=false;f.target_unavailable_reason="The target position could not be read. Try again.";
    const auto out=nav.observe(f);
    require(out.mode==Mode::Off&&!out.movement&&speech(out).find(f.target_unavailable_reason)!=std::string::npos,
        "unknown target reads must stop movement and speak their reason instead of claiming the target vanished");
    f=frame(.2);
    require(nav.observe(f).mode==Mode::Off&&!nav.observe(f).movement,"read recovery must never resume automatic walking by itself");
}
void speech_output_priority() {
    NavigationFollower nav;nav.start(Mode::Manual,frame());
    ReaderCore core;
    Frame native{"same-widget",MenuSnapshot{"choices","Continue","",0,2,true,true,true},
        DialogueSnapshot{"line-2","","A native caption.",true,true}};
    SpeechQueue queue;
    for(const auto& event:core.observe(native))queue.push(event);
    const auto stopped=nav.stop("Navigation stopped. A scripted scene is active.");
    require(!stopped.speech.empty()&&stopped.speech.front().interrupt,"the follower stop must retain its default explicit priority");
    for(const auto& event:navigation_speech_for_output(stopped,true))queue.push(event);
    auto event=queue.pop();
    require(event&&event->text=="A native caption.","a passive navigation stop must not erase the first native caption");
    event=queue.pop();
    require(event&&event->text=="Continue. 1 of 2","the current native choice must precede a passive stop notice");
    event=queue.pop();
    require(event&&event->text=="Navigation stopped. A scripted scene is active."&&!event->interrupt,
        "passive stop feedback must follow native dialogue and choices without interrupting");
    require(!queue.pop()&&core.observe(native).empty(),"native captions must survive their first capture because later captures dedupe them");
    require(stopped.speech.front().interrupt,"adapting output must not mutate the original update");

    queue.push({"A native caption.",true});
    for(const auto& output:navigation_speech_for_output(stopped,false))queue.push(output);
    event=queue.pop();
    require(event&&event->text=="Navigation stopped. A scripted scene is active."&&event->interrupt&&!queue.pop(),
        "an explicit stop must retain its interrupting command priority");

    NavigationFollower turn;
    turn.start(Mode::Manual,at(0,{0,0,0},{{0,0,0},{300,0,0},{300,300,0}}));
    const auto running=turn.observe(at(.5,{302,4,0},{{302,4,0},{300,300,0}}));
    require(running.mode==Mode::Manual&&interrupting(running),"the priority check needs an actual running real-turn instruction");
    const auto instruction=navigation_speech_for_output(running,true);
    require(!instruction.empty()&&instruction.front().interrupt,"passive output must not lower an important running turn instruction");
    queue.push({"Earlier speech",true});for(const auto& output:instruction)queue.push(output);
    event=queue.pop();
    require(event&&event->text==instruction.front().text&&event->interrupt,"a real turn must retain interrupting queue behavior");
    require(navigation_speech_for_output(NavigationUpdate{},true).empty(),"a silent stop must not invent a spoken notice");
}
void manual_beacon_tracks_live_position() {
    const auto sample=[](double now,Vec3 feet) {
        auto f=at(now,feet,{{0,0,0},{300,0,0},{300,500,0}});
        f.path.right={0,1,0};f.path.up={1,0,0};
        f.use_beacon=true;
        return f;
    };
    auto f=sample(0,{0,0,0});
    NavigationFollower nav;
    const auto first=nav.start(Mode::Manual,f);
    require(first.beacon&&near(first.beacon->remaining_metres,8.),
        "the initial distance must include both legs of the route");
    f=sample(.2,{278,-16,0});
    const auto approaching=nav.observe(f);
    require(approaching.beacon&&std::abs(approaching.beacon->azimuth_degrees)<15,
        "the cue must stay ahead as the player approaches the corner");
    f=sample(.26,{281,38,0});
    const auto live_leg=nav.manual_leg(f.position,100.);
    require(live_leg&&near(live_leg->second.y,500),"refresh must use the outgoing lane once the player reaches it");
    const auto rounding=nav.observe(f);
    require(rounding.beacon&&rounding.beacon->azimuth_degrees>78&&rounding.beacon->azimuth_degrees<98,
        "the cue must follow the outgoing leg once the player reaches it");
    require(route_beacon_interval_ms(rounding.beacon->remaining_metres)<
        route_beacon_interval_ms(first.beacon->remaining_metres),"the pulse interval must shorten with remaining route distance");

    NavigationFollower skipped_sample;
    skipped_sample.start(Mode::Manual,sample(0,{0,0,0}));
    const auto same_position=skipped_sample.observe(sample(.45,f.position));
    require(same_position.beacon&&near(same_position.beacon->azimuth_degrees,rounding.beacon->azimuth_degrees)&&
        near(same_position.beacon->remaining_metres,rounding.beacon->remaining_metres),
        "crossing a turn between samples must give the same bearing and distance at the same position");
    f=sample(.3,{720,-300,0});
    const auto detour=nav.observe(f);
    require(detour.replan==NavigationReplan::OffRoute&&!detour.beacon,
        "manual guidance must request a new path when the player leaves the corridor");

    auto hairpin=at(0,{0,0,0},{{0,0,0},{300,0,0},{0,30,0}});
    hairpin.use_beacon=true;
    NavigationFollower reversing;
    reversing.start(Mode::Manual,hairpin);
    hairpin.position={275,28,0};hairpin.sample_seconds=hairpin.path_sample_seconds=.2;
    const auto before_hairpin=reversing.manual_leg(hairpin.position,100.);
    require(before_hairpin&&near(before_hairpin->second.x,300),"guidance toward a hairpin must lead to its pivot");
}

void directional_beacon() {
    for (auto mode : {Mode::Manual,Mode::Automatic}) {
        NavigationFollower nav;
        auto f=frame();
        f.use_beacon=true;
        const auto start=nav.start(mode,f);
        require(start.mode==mode&&start.beacon&&near(start.beacon->azimuth_degrees,-90)
            &&near(start.beacon->remaining_metres,6),
            "the first pulse must point left to the corner and use the distance around it");
        require(start.speech.size()==1&&speech(start).find("Door")!=std::string::npos
            &&speech(start).find("metres")==std::string::npos,"start announces the selected target once");
        require(start.movement.has_value()==(mode==Mode::Automatic),"a beacon must preserve movement ownership");
        f=frame(.3,{-200,0,0});
        f.use_beacon=true;
        const auto turn=nav.observe(f);
        require(turn.beacon&&near(turn.beacon->azimuth_degrees,0)&&turn.speech.empty()
            &&route_beacon_interval_ms(turn.beacon->remaining_metres)<route_beacon_interval_ms(start.beacon->remaining_metres),
            "progress through the corner must turn and accelerate the cue without speech");
        f.sample_seconds=f.path_sample_seconds=.4;
        f.path.right={0,1,0};
        f.path.up={-1,0,0};
        checked_ground(f);
        const auto turned_camera=nav.observe(f);
        require(turned_camera.beacon&&near(turned_camera.beacon->azimuth_degrees,90),
            "the live control axes must turn the same leg to the right");
        require(!nav.observe(f,true).speech.empty(),"explicit directions must stay available");
        f.use_beacon=false;
        require(!nav.observe(f).speech.empty(),"failure of beacon playback must restore spoken directions");
        f.retry_vibration=true;
        const auto retry=nav.observe(f);
        require(retry.beacon&&near(retry.beacon->azimuth_degrees,90)&&retry.speech.empty(),
            "a motor retry needs a fresh bearing without repeating an unchanged spoken turn");
        f.retry_vibration=false;
        f.use_beacon=true;
        f.sample_seconds=f.path_sample_seconds=.5;
        f.interaction_available=true;
        const auto arrival=nav.observe(f);
        require(arrival.mode==Mode::Off&&!arrival.beacon&&speech(arrival).find("At Door")!=std::string::npos,
            "arrival must clear the cue and keep interaction feedback");
    }
    NavigationFollower nav;
    auto f=frame();
    f.use_beacon=true;
    nav.start(Mode::Manual,f);
    f.position={250,0,0};f.sample_seconds=.1;
    const auto replan=nav.observe(f);
    require(replan.replan==NavigationReplan::OffRoute&&!replan.beacon,"discard the old cue while rerouting");
    f.path.valid=false;f.route_unavailable_reason="No complete route.";
    const auto waiting=nav.observe(f);
    require(!waiting.beacon&&speech(waiting).find("Waiting")!=std::string::npos,"route problems keep speech feedback");
    require(route_beacon_interval_ms(0)==220&&route_beacon_interval_ms(1e9)<=1200,
        "the cadence must allow the cue to finish and remain bounded at long distances");

    NavigationFollower detour;
    f=at(0,{0,0,0},{{0,0,0},{4000,0,0},{4000,200,0},{0,200,0}});
    f.use_beacon=true;
    const auto around_wall=detour.start(Mode::Manual,f);
    require(around_wall.beacon&&speech(around_wall).find("Walking route is 82 metres.")!=std::string::npos,
        "a long detour to an adjacent target must explain the full walking distance at beacon start");

    NavigationFollower steep;
    f=at(0,{0,0,0},{{0,0,0},{100,0,1000}});
    f.use_beacon=true;
    require(steep.start(Mode::Manual,f).beacon.has_value(),"a directional leg starts the beacon");
    f.sample_seconds=.1;f.position={20,0,0};
    auto vertical=steep.observe(f);
    require(!vertical.beacon&&!vertical.speech.empty(),"a leg without horizontal guidance can be spoken");
    f.sample_seconds=.2;f.position={0,0,0};
    require(steep.observe(f).beacon.has_value(),"the cue resumes when a bearing returns");
    f.sample_seconds=.3;f.position={20,0,0};
    vertical=steep.observe(f);
    require(!vertical.beacon&&vertical.speech.empty(),"a brief loss of bearing must not repeat the same directions");
}
}
void merchant_ship_rules() {
    using namespace merchant_ships;
    const auto* first=ship(206);
    const auto* third=ship(199);
    const auto* fifth=ship(207);
    require(ships.size()==5&&first&&third&&fifth&&!ship(999),"the five authored Merchant Ships");
    require(third->retired_flag==947&&third->main_progress==7000&&!third->radar&&
        std::string_view(third->event)=="GimEv_MerchantShip_03","ship 199 keeps its authored flag, progress and event");
    require(!shown(*first,false,6000,{})&&shown(*first,false,6010,{})&&shown(*first,false,0,{}),
        "main progress and the post-game state gate each ship");
    require(!shown(*first,true,8000,{})&&!shown(*first,std::nullopt,8000,{})&&!shown(*first,false,std::nullopt,{}),
        "a retired ship or an unread value stays hidden");
    require(!shown(*fifth,false,9000,22)&&!shown(*fifth,false,9000,std::nullopt)&&!shown(*fifth,false,0,5)&&
        shown(*fifth,false,8000,23)&&shown(*fifth,false,0,23),"the fifth ship also needs radar progress 23");
    require(marker_ship(marker_id(205))==205&&!marker_ship("merchant:999")&&!marker_ship("merchant:0205")&&
        !marker_ship("merchant:")&&!marker_ship("merchant:205x")&&!marker_ship("merchant:+205")&&
        !marker_ship("merchant:-206")&&!marker_ship("marker:205")&&!marker_ship(""),
        "only an exact ship marker selects a ship");
}
NavigationFrame sailing(double now,Vec3 airship,Vec3 ship) {
    NavigationFrame f;
    f.world="field-1";f.player="airship-1";f.target="merchant:206";f.target_label="Merchant ship";
    f.position=airship;f.sample_seconds=f.path_sample_seconds=now;
    f.field_eligible=f.target_available=f.use_beacon=true;
    f.path={{airship,{ship.x,ship.y,airship.z}},{1,0,0},{0,1,0},100,true,false};
    f.path_id=1;
    f.arrival_message="At the merchant ship. Use the game's interaction control to continue.";
    return f;
}
void manual_beacon_follows_a_sailing_merchant_ship() {
    NavigationFollower nav;
    const auto start=nav.start(Mode::Manual,sailing(0,{0,0,500},{0,3000,0}));
    require(start.mode==Mode::Manual&&start.beacon&&near(start.beacon->azimuth_degrees,0)&&
        near(start.beacon->remaining_metres,30),"the beacon starts on the ship's live position");
    // The same ship sails east while the airship closes in.
    const auto moved=nav.observe(sailing(.2,{0,500,500},{1000,3000,0}));
    require(moved.mode==Mode::Manual&&moved.replan==NavigationReplan::None&&moved.beacon&&
        moved.beacon->azimuth_degrees>15&&moved.beacon->azimuth_degrees<30&&
        near(moved.beacon->remaining_metres,std::hypot(10.,25.)),"the beacon follows the moving ship");
    auto reached=sailing(.4,{990,2990,500},{1000,3000,0});
    reached.activation_reached=true;
    const auto arrived=nav.observe(reached);
    require(arrived.mode==Mode::Off&&speech(arrived).find("At the merchant ship")!=std::string::npos,
        "the interaction prompt ends guidance at the ship");

    NavigationFollower gone;
    gone.start(Mode::Manual,sailing(0,{0,0,500},{0,3000,0}));
    auto vanished=sailing(.2,{0,100,500},{0,3000,0});
    vanished.target_available=false;
    vanished.target_unavailable_reason="The merchant ship is no longer visible.";
    const auto stopped=gone.observe(vanished);
    require(stopped.mode==Mode::Off&&speech(stopped).find("no longer visible")!=std::string::npos,
        "a ship that leaves the world stops its beacon");
}
int main() {
    FlightProgress flight;
    require(!flight.observe(0,0,120,false),"start is spoken separately");
    require(!flight.observe(2,44,116,false),"ignore momentary course change");
    require(flight.observe(2.5,45,114,false),"sustained change of direction");
    require(!flight.observe(6,45,114,false),"no chatter when stopped");
    require(flight.observe(8,45,49,true),"distance milestone");
    require(!flight.observe(8.2,45,46,false),"suppress passing terrain");
    require(flight.observe(11,45,5,false),"final approach");
    require(flight.observe(12.5,45,4,true),"new landing opportunity");
    require(!flight.observe(14,45,4,true),"no repeated landing cue");
    require(flight.observe(16,45,10,true),"moving away");
    require(!flight.observe(19,45,13,true),"one warning for sustained drift");
    require(!flight.observe(20,45,4,std::nullopt),"unreadable terrain cannot imply a landing");
    flight={};
    require(!flight.observe(30,179,6,false)&&!flight.observe(35,-179,6,false),"wraparound keeps the heading");
    require(!flight.observe(40,0,std::numeric_limits<double>::infinity(),true),"reject invalid samples");

    try {
        verified_pickup_guidance();shard_direction_only();held_beacon_corner();failed_floor_turn_renews_expired_proof();
        native_walking_basis();activation_endpoint_arrival();native_agent_and_speed_policy();capsule_speed_bound();manual_and_auto();corners_and_replanning();cancellation_guards();freshness_blocking_and_geometry();arrival_and_explicit_mode_switch();
        chatter_and_turns();manual_without_ground_proof();active_target_following();mog_tag_chase();native_route_failure_feedback();target_read_failure_feedback();speech_output_priority();grazing_obstruction_holds_before_stopping();own_ground_check_is_not_lost_progress();stall_credit_edges();real_block_under_repeated_checks();surface_following_corridor_and_progress();
        verified_capsule_routes();walking_path_around_a_town_building();nearby_target_does_not_require_a_route();capsule_route_renewal_keeps_the_turn();
        slow_progress_into_a_narrow_interaction();reroute_from_live_position();directional_beacon();manual_beacon_tracks_live_position();rowing_around_obstacles();
        merchant_ship_rules();manual_beacon_follows_a_sailing_merchant_ship();
        std::cout<<"Navigation follower checks passed\n";return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
