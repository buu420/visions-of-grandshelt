#include "../src/QuestApproaches.hpp"
#include "../src/ShieldRoutes.hpp"
#include "../src/StoryInputValidation.hpp"
#include "resonance/TreasureRadar.hpp"
#include "../src/OpeningStoryValidation.hpp"
#include "../src/ChapterTwoStory.hpp"
#include "../src/ChapterThreeStory.hpp"
#include "../src/ChapterThreeWaterShrine.hpp"
#include "../src/ChapterThreeShrineBridges.hpp"
#include "../src/ChapterFourStory.hpp"
#include "../src/ChapterFiveLibrary.hpp"
#include "../src/ShardRoutes.hpp"
#include "../src/ForestPath.hpp"
#include "../src/MawTrail.hpp"
#include "../src/FieldLinks.hpp"
#include "../src/LocalWalk.hpp"
#include "../src/ChapterFiveStory.hpp"
#include "../src/ChapterSixLab.hpp"
#include <array>
#include <iostream>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>
using namespace resonance;
using namespace resonance::story_input_detail;
namespace {
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
void mysidia_story_requires_the_current_phase_and_goal() {
    using namespace chapter_five;
    FilteredPoint goal{};
    goal.role=0;
    goal.map_kind=0;
    goal.map_id=2130;
    require(chapter_step_matches(passages[0],2130,5080,{&goal,1})&&
            !chapter_step_matches(passages[0],3190,5080,{&goal,1})&&
            !chapter_step_matches(passages[0],2130,5180,{&goal,1}),
        "the Arcane Library entrance is an intermediate step only for the matching town objective");
    goal.map_id=3210;
    require(chapter_step_matches(memory_events[0],3211,5130,{&goal,1})&&
            chapter_step_matches(passages[3],3212,5160,{&goal,1})&&
            !chapter_step_matches(passages[3],3212,5150,{&goal,1}),
        "the prior journal row guides the memory scene before the south passage becomes a return leg");
    goal.map_id=3190;
    require(chapter_step_matches(memory_interactions[3],3210,5170,{&goal,1})&&
            !chapter_step_matches(memory_interactions[3],3210,5165,{&goal,1}),
        "the return book is a Story target when the first visit ends");
    const Vec3 camp{-2551,77322,102},junction{2100,39700,102},outer{-578,16517,2};
    const FilteredPoint tent_goal{0,0,3211,true,{6,1}},gate_goal{0,0,3210,true,{3,0}},
        battlefield{0,0,10040,true,{6,0}},book{0,0,3200,true,{2,27}};
    const auto matches=[&](int map,int phase,Vec3 at,FilteredPoint target,int actor,int to,int entry) {
        const std::array points{book,target};
        const auto* passage=battlefield_passage(map,phase,at,points);
        return passage&&passage->actor==actor&&passage->destination==to&&passage->entry==entry;
    };
    require(matches(3211,5250,camp,tent_goal,16,3211,5002)&&
        matches(3211,5260,camp,gate_goal,14,3212,4003)&&matches(3212,5260,junction,gate_goal,12,3210,4001),
        "leave Umbra by the second camp junction, not the first visit's passage");
    require(matches(3211,5270,camp,battlefield,14,3212,4003)&&
        matches(3212,5270,junction,battlefield,12,3210,4001)&&matches(3210,5270,outer,battlefield,18,10044,0),
        "recover from backtracking to the camp while travelling to the Battlefield");
    require(matches(10044,5270,{0.,50000.,5102.},battlefield,0,10042,2)&&
        !battlefield_passage(10044,5260,outer,{&gate_goal,1}),"follow the current Battlefield crossing");
    require(!battlefield_passage(3211,5260,{-1250,-12650,100},{&gate_goal,1})&&
        !battlefield_passage(3211,5240,camp,{&tent_goal,1})&&!battlefield_passage(3210,5270,outer,{&book,1})&&
        !battlefield_passage(3210,5270,outer,{&gate_goal,1}),"reject a different room, phase or journal marker");
    const auto* tent=memory_tent_exit(5130,{-2200.,104556.,102.15});
    require(tent&&tent->actor==4&&tent->destination==3211&&tent->entry==6002&&
            !memory_tent_exit(5130,{-1200.,-13850.,102.15})&&
            !memory_tent_exit(5200,{-2200.,104556.,102.15}),
        "a first-visit tent detour leads back to the path for the same objective");
    goal.map_id=3200;
    require(chapter_step_matches(passages[5],3190,5180,{&goal,1})&&
            chapter_step_matches(passages[6],2130,5180,{&goal,1})&&
            chapter_step_matches(memory_events[3],3200,5190,{&goal,1})&&
            !chapter_step_matches(memory_events[3],3200,5180,{&goal,1}),
        "tower guidance moves from the library and city exits to the current summit objective");
    goal.role=1;
    require(!chapter_step_matches(memory_events[3],3200,5190,{&goal,1}),
        "a waypoint without the active goal does not authorize the summit");
    goal.role=0;
    goal.map_id=3210;
    require(chapter_step_matches(memory_events[4],3210,5205,{&goal,1})&&
            !chapter_step_matches(memory_events[4],3210,5165,{&goal,1})&&
            chapter_step_matches(passages[7],3210,5210,{&goal,1})&&
            passages[7].destination==3212&&passages[7].entry==4000,
        "the open gate follows the second visit event only on the matching side");
    goal.map_id=3212;
    require(chapter_step_matches(memory_events[5],3212,5210,{&goal,1})&&
            chapter_step_matches(passages[8],3212,5220,{&goal,1})&&
            !chapter_step_matches(passages[8],3212,5230,{&goal,1})&&
            chapter_step_matches(passages[9],3212,5230,{&goal,1}),
        "the second visit junction, encounter and eastern passage follow successive objectives");
    require(inside_tower_entrance({-1200.,0.,146.768})&&!inside_tower_entrance(tower_entrance_landing)&&
            !inside_tower_entrance({-1200.,0.,4586.367}),
        "the tower doorway is used only until the player reaches the bottom of the ramp");
}
void shard_routes_follow_current_landings_and_visits() {
    using K=PickupStep::Kind;
    const auto expect=[](int map,int shard,int area,Vec3 feet,K kind,int id,int point=0) {
        const auto s=pickups::shard_link(map,shard,area,feet);
        require(s.kind==kind&&s.id==id&&s.point==point,"shard should use the next stop on the current floor");
    };
    for(int id:{60,61}) {
        expect(3070,id,0,{7600,37600,806},K::Lift,71,802);
        expect(3070,id,3,{7200,37000,2813},K::Lift,69,2800);
        expect(3070,id,3,{10030,39800,3203},K::Lift,72,3194);
        expect(3070,id,1,{12650,37000,1213},K::Lift,70,1592);
    }
    expect(3070,60,1,{13730,41000,2410},K::Direct,0);
    expect(3070,61,1,{13730,41000,2410},K::Lift,68,1992);
    expect(3070,61,5,{9800,40200,1209},K::Direct,0);
    expect(3080,40,1,{20,11200,2},K::Passage,11,2);
    expect(3080,38,7,{1650,-9400,1100},K::Ladder,2,1);
    expect(3080,39,8,{800,39255,2},K::Boat,48);
    expect(2130,18,0,{9920,0,402},K::Warp,14,1);
    expect(2130,17,3,{18300,1230,5050},K::Warp,14,2);
    expect(2130,18,3,{18300,1230,5050},K::Direct,0);
    for(int id:{6,7,8}) {
        expect(3030,id,0,{-6500,0,2},K::TowerDoor,12);
        expect(3030,id,0,{-4800,0,2},K::Direct,0);
    }
    expect(3040,14,0,{0,0,2},K::Bridge,1);
    expect(3040,15,0,{0,0,2},K::Passage,1,1);
    expect(3040,14,0,{7650,0,-1510},K::Passage,12,2);
    for(int id:{45,46})expect(3130,id,0,{150,1900,7},K::Passage,5,3);
    expect(3130,45,1,{800,13700,2},K::Ladder,30);
    expect(3130,46,1,{800,13700,2},K::Switch,38);
    for(int id:{2,3})expect(3150,id,0,{0,0,2},K::Passage,1,2);
    expect(3150,2,2,{0,-36800,2},K::Door,22);
    expect(3150,3,6,{0,-70500,2},K::Door,12);
    expect(3160,11,0,{28300,6555,402},K::Threshold,16);
    expect(3160,11,1,{30600,3200,1182},K::Direct,0);
    for(int id:{4,5,6,7}) {
        expect(3200,id,0,{-1200,0,147},K::TowerDoor,12);
        expect(3200,id,0,{1030,0,152},K::Direct,0);
    }
    expect(3211,3,0,{24,-15550,2},K::Passage,8,6005);
    expect(3211,4,0,{24,-15550,2},K::CampExit,1,3213);
    expect(3211,4,7,{-2500,77850,102},K::Direct,0);
    expect(3220,35,0,{0,0,32},K::Passage,10,3);
    expect(3220,34,0,{0,0,32},K::Passage,1,1);
    expect(3220,36,3,{1500,-8800,2},K::Warp,18);
    expect(3220,35,7,{1350,5350,18},K::Warp,11);
    expect(3220,35,7,{1450,7530,-150},K::Ladder,21);
    expect(3220,35,8,{425,8243,1540},K::Direct,0);
    expect(3220,36,0,{0,0,std::numeric_limits<double>::quiet_NaN()},K::Direct,0);
    expect(3070,60,-1,{7600,37600,806},K::Direct,0);
    expect(3250,82,7,{1218,57546,1502},K::Direct,0);
}
void field_links_follow_reachable_landings_in_both_directions() {
    // Only complete walks can be returned. The direct approach is blocked
    // and the shortcut crossing the same coordinates is on another floor.
    const auto end=[](Vec3 v){return v.x==4&&v.y==0&&v.z==0;};
    const auto sweep=[](Vec3 a,Vec3 b)->std::optional<Vec3>{
        if(std::abs(b.y)>3||b.x<0||b.x>5)return {};
        if(a.x<2&&b.x>=2&&std::abs(b.y)<2)return {};
        return Vec3{b.x,b.y,a.z};
    };
    const auto lane=field_links::local_walk({0,0,0},{4,0,0},1.,sweep,end);
    require(lane.size()>1&&end(lane.back())&&
        field_links::local_walk({0,0,2},{4,0,0},1.,sweep,end).empty(),"walk around the obstruction on a supported floor only");
    using field_links::Link;
    using K=PickupStep::Kind;
    // A shard above the trail may need a detour to the entrance. A
    // tied rope isn't an upward route. Both descents require a real ladder.
    const auto thunder=[](int area,bool middle,int mask,bool entry=false) {
        return pickups::thunderclap(area,entry?Vec3{}:Vec3{8302.,523.,1202.},
            middle?pickups::Trail::Middle:pickups::Trail::High,(mask&1)!=0,(mask&2)!=0,(mask&4)!=0);
    };
    for(int mask=0;mask<8;++mask) {
        const auto to_main=[&](int area) {
            return pickups::thunderclap(area,{},pickups::Trail::Main,(mask&1)!=0,(mask&2)!=0,(mask&4)!=0);
        };
        require(to_main(0).kind==K::Direct,"the main trail shard never points back up the ladder");
        require((mask&4)?to_main(3).id==2&&to_main(3).point==1:to_main(3).id==19,"descend from high trail first");
        require((mask&1)?to_main(1).id==1&&to_main(1).point==1:to_main(1).id==18,"descend to main trail second");
        const auto bottom=thunder(0,true,mask),shortcut=thunder(0,true,mask,true);
        require((mask&1)?bottom.kind==K::Ladder&&bottom.id==1:bottom.kind==K::ReturnSave&&bottom.id==12,
            "return to the save point until the trail ladder is lowered");
        require((mask&2)?shortcut.kind==K::Ladder&&shortcut.id==3:
                (mask&1)?shortcut.id==1:shortcut.kind==K::TrailExit,"entrance shortcut or high trail");
        const auto top=thunder(3,true,mask),middle=thunder(1,false,mask);
        require((mask&4)?top.kind==K::Ladder&&top.id==2&&top.point==1:top.kind==K::Rope&&top.id==19,
            "lower the upper rope before descending");
        require((mask&4)?middle.kind==K::Ladder&&middle.id==2&&!middle.point:
                (mask&1)?middle.id==1&&middle.point==1:middle.kind==K::Rope&&middle.id==18,"no climb from below a tied rope");
        require(thunder(1,true,mask).kind==K::Direct&&thunder(3,false,mask).kind==K::Direct,
            "target already on the player's trail");
    }
    // The first door is a dead end, even though its entrance is close.
    const std::array links{
        Link{pickups::gate(90,5),0,4},Link{pickups::gate(12,14),0,1},
        Link{pickups::ladder(2,true),1,2},Link{pickups::ladder(2),2,1},
        Link{pickups::gate(15,13),1,0},Link{pickups::gate(8,3),2,3}};
    const auto route=[&](int from,int to,int ladder=-1) {
        return field_links::next(links,from,to,ladder,[](int a,int b){return a==b;});
    };
    require(route(0,3).id==12&&route(1,3).kind==K::Ladder&&route(1,3).point==1&&route(2,3).id==8,
        "the next step follows the passage, ladder down, then exit");
    require(route(2,0).kind==K::Ladder&&route(2,0).point==0&&route(1,0).id==15,
        "a return trip uses the lower end of the ladder and the live reverse door");
    require(route(1,0,2).point==1&&route(2,0,2).point==0&&route(0,0,2).id==12,
        "selecting a ladder uses its reachable end or an intervening door");
    require(route(0,0).kind==K::Direct&&route(3,0).kind==K::Direct&&route(1,5).kind==K::Direct&&
        route(-1,0).kind==K::Direct&&route(2,-1).kind==K::Direct,
        "prefer ordinary walks and never invent return links or loop when disconnected");
    using namespace chapter_five::library;
    const auto exit=Vec3{-700,0,100};
    require(pickups::between(3060,{2195,9299,802},exit).id==59&&
        pickups::between(3060,{4550,13247,1602},exit).other==14&&
        pickups::between(3060,{1300,12000,2},exit).id==4&&
        pickups::between(3060,{0,0,2},exit).kind==K::Direct,"return via ladder, upper switch, then the lower passage");
    require(pickups::between(3060,{2526,10700,1602},exit).other==12,
        "the west landing has a different elevator from the inner walkway");
    const Vec3 shrine_exit{-1450,15005,200};
    const auto alcove=pickups::between(3240,{-2910,-1445,-1534},shrine_exit);
    const auto tunnel=pickups::between(3240,{-1710,-1900,-3298},shrine_exit);
    require(alcove.id==1&&alcove.point==1&&tunnel.id==0&&tunnel.point==0&&
        pickups::between(3240,{-1610,1900,-1540},shrine_exit).id==4,
        "descend, cross the lower corridor, climb the other ladder and use the outward passage");
    require(pickups::between(2120,{2282,-2063,807},exit).point==1&&
        pickups::between(3271,{0,37384,102},{-2891,-37912,200}).id==3&&
        pickups::between(3100,{-1294,-7522,2},{-630,5470,80}).id==16,
        "outward routes use the current landing even after a shard is gone");
    const auto below=pickups::library_route({31622,47176,12202},Floor::ForbiddenWing,false);
    const auto back=pickups::library_route({31025,46715,11302},Floor::Entrance);
    require(below.kind==K::Ladder&&below.point==1&&back.kind==K::Passage&&back.id==0,
        "return from the wing balcony to the lower save and outward portal");
}
void pickup_routes_use_the_current_floor_and_live_next_stop() {
    using namespace chapter_five::library;
    using K=PickupStep::Kind;
    using pickups::toward;
    const Vec3 entrance{30205,46800,502},wing{31025,46715,11302},ledge{31622,47176,12202};
    const auto link=[&](int id,bool shard,Vec3 p,Leg leg) {
        const auto step=toward(3190,id,shard,p);
        return step.kind==K::Library&&step.id==static_cast<int>(leg);
    };
    for(int chest:{7,27,28,29,30})
        require(link(chest,false,entrance,Leg::FirstRamp),"each closed chest starts at the entrance ramp");
    require(link(26,true,entrance,Leg::FirstRamp)&&toward(3190,25,true,entrance).kind==K::Direct&&
        link(7,false,{29595,45090,4110},Leg::Platform2)&&link(30,false,{29600,45090,5910},Leg::Platform3)&&
        link(29,false,{29055,45390,2320},Leg::Platform3),"balcony connections work in both directions");
    require(toward(3190,26,true,wing).kind==K::Ladder&&toward(3190,27,false,wing).id==6&&
        toward(3190,27,false,ledge).kind==K::Direct&&toward(3190,26,true,ledge).kind==K::Direct&&
        toward(3190,25,true,ledge).point==1&&toward(3190,25,true,wing).point==2,
        "the upper chest and shard share the ladder while the entrance shard returns through the portal");
    require(toward(3190,26,true,{28100,48300,7710}).point==4000&&
        toward(3190,26,false,entrance).kind==K::Direct&&toward(3190,25,true,{}).kind==K::Direct&&
        toward(3190,27,false,{NAN,0,0}).kind==K::Direct,"never invent links for the wrong type or unrecognized floor");
    require(toward(3100,11,true,{-830,10265,2}).kind==K::Direct&&
        toward(3100,13,true,{-830,10265,2}).kind==K::Ladder&&
        toward(3100,12,true,{10,10265,1802}).id==1&&
        toward(3100,13,true,{2905,7125,813}).id==15&&
        toward(3100,13,true,{-795,-3425,2}).id==2,"follow the two waterfall ladders and the upper passage in order");
    require(toward(3280,124,true,{-8235,12500,102}).kind==K::Direct&&
        toward(3060,79,true,{-2000,12000,2}).kind==K::Lift&&
        toward(3271,1,true,{-5597,43164,102}).kind==K::Direct&&
        toward(3180,14,true,{-500,-11720,102}).id==9,
        "re-evaluate the same pickup on the far side rather than sending the player back");
    struct Sample {int map,id;Vec3 start;K kind;int next;};
    for(const Sample& s:std::array{
        Sample{2040,8,{-4800,-600,2},K::Ladder,2},Sample{2120,11,{2800,1600,202},K::Ladder,7},
        Sample{3060,79,{0,0,2},K::Passage,0},Sample{3070,59,{0,37000,2},K::Lift,71},
        Sample{3080,38,{-410,0,2},K::Passage,0},Sample{3080,39,{-410,0,2},K::Ladder,0},
        Sample{3080,40,{-410,0,2},K::Passage,16},Sample{3100,11,{15,5480,2},K::Passage,12},
        Sample{3110,59,{0,22700,2},K::Passage,9},Sample{3140,11,{-10600,14392,-1382},K::Door,18},
        Sample{3180,14,{439,185,102},K::Passage,8},Sample{3240,10,{-1600,14150,102},K::Passage,3},
        Sample{3271,1,{-2898,-37529,2},K::Passage,0},Sample{3280,124,{-3199,-171172,2902},K::Passage,5}}) {
        const auto step=toward(s.map,s.id,true,s.start);
        require(step.kind==s.kind&&step.id==s.next&&toward(s.map,s.id,false,s.start).kind==K::Direct,
            "a missed shard selects the correct local link without redirecting another object");
    }
    require(toward(3250,82,true,{-360,16060,2}).kind==K::Direct&&
            toward(3250,84,true,{-360,16060,2}).kind==K::Direct&&
            toward(3250,82,true,{1240,57640,1502}).kind==K::Direct,
        "a shrine shard must not redirect exploration to a remote trial or back down the ladder");
}
void library_story_routes_from_the_current_floor_to_an_unfinished_tome() {
    using namespace chapter_five::library;
    require(ledge_above_save({31770,47666,12202})&&!ledge_above_save({31523,46786,11302})&&
            other_save_floor(6,11302)&&other_save_floor(11,502)&&!other_save_floor(11,11302)&&
            !other_save_floor(6,502)&&!other_save_floor(8,12202),
        "separate the library entrance and wing, with a ladder from the upper ledge");
    const std::array all_tomes{5,8,9,10,31};
    const std::array east_tome{8};
    const std::array north_tome{31};
    require(next_leg(Floor::Entrance,all_tomes,false)==Leg::FirstRamp&&
            next_leg(Floor::WestRamp,all_tomes,false)==Leg::SecondRamp&&
            next_leg(Floor::SouthHall,all_tomes,false)==Leg::Platform1,
        "the entrance climbs both ramps before boarding platform one");
    require(next_leg(Floor::MainHall,all_tomes,false)==Leg::Platform3&&
            next_leg(Floor::WestBalcony,all_tomes,false)==Leg::TomeA,
        "the lower west balcony is reached from platform three");
    require(next_leg(Floor::WestBalcony,east_tome,false)==Leg::Platform3&&
            next_leg(Floor::MainHall,east_tome,false)==Leg::Platform5,
        "after the west tome, the route returns to the main hall and uses platform five");
    require(!needs_disembark(37,{},true,false)&&!needs_disembark(37,32,false,false),
        "a stale completion or a different platform must not turn boarding into disembarking");
    require(needs_disembark(37,37,false,false)&&needs_disembark(37,{},true,true),
        "keep the disembark instruction on the same deck after an observed or active ride");
    require(next_leg(Floor::NorthGallery,north_tome,false)==Leg::TomeE&&
            next_leg(Floor::NorthGallery,{},true)==Leg::Portal&&
            next_leg(Floor::MainHall,{},false)==std::nullopt,
        "the portal is offered only for the disclosed next objective after the tomes");
    require(next_leg(Floor::EastBalcony,{},true)==Leg::Platform5&&
            next_leg(Floor::MainHall,{},true)==Leg::Platform6&&
            next_leg(Floor::ForbiddenWing,{},true)==Leg::BossTome,
        "the portal route first returns to the main hall and resumes after the native transfer");
    require(floor_at({29055,45390,2320})==Floor::WestBalcony&&
            floor_at({29055,45390,5915})==Floor::MainHall&&
            floor_at({29055,45390,12430})==Floor::ForbiddenWing&&
            !floor_at({29055,45390,3500}),
        "overlapping coordinates are distinguished by height and the platform shaft is not a floor");
    for(const auto feet:{Vec3{30720,48522,6149},Vec3{30510,48648,6290},Vec3{30138,48792,6500},
            Vec3{29400,48852,6920},Vec3{28098,48198,7710},Vec3{28281,47809,7702},
            Vec3{28132,47468,7702},Vec3{27588,46799,7702}}) {
        require(floor_at(feet)==Floor::NorthGallery&&next_leg(*floor_at(feet),north_tome,false)==Leg::TomeE,
            "the north ramp and portal walkway stay on the gallery reached from platform six");
    }
    require(floor_at({28808,44602,7702})==Floor::SouthGallery&&
            floor_at({31695,46535,7662})==Floor::MainHall,
        "the north gallery boundaries do not include the south shelves or the east stair approach");
    require(at_north_gallery_crest({28168,48289,7689})&&at_north_gallery_crest({28263,48387,7611})&&
            !at_north_gallery_crest({28168,48289,5902})&&!at_north_gallery_crest({28350,48325,7689}),
        "the crest's shorter swept probes cover both stalls and stay on the north ramp");
    for(const auto& link:connections) {
        require(floor_at(link.first_walkway)==link.first&&floor_at(link.second_walkway)==link.second,
            "every ramp or platform approach belongs to the floor from which Story offers it");
    }
}
void ultima_story_uses_unlocked_clear_save_and_current_movement() {
    using Leg=UltimaStoryLeg;
    require(!ultima_story_leg(false,10,20001,1)&&!ultima_story_leg({},10,20001,1),
        "a visible post-credits route requires a verified cleared save");
    require(!ultima_story_leg(true,{},20001,1)&&!ultima_story_leg(true,0,20001,1),
        "wait for the game's radar scene before offering the route");
    require(ultima_story_leg(true,10,20002,1)==Leg::Deck&&
        ultima_story_leg(true,10,20001,1)==Leg::Helm,
        "a clear save follows the Enterprise deck and helm instead of the tower objective");
    require(ultima_story_leg(true,10,1000,2)==Leg::Flight&&
        ultima_story_leg(true,10,1000,1)==Leg::Crater,
        "Story switches from airship guidance to the world-map walking leg");
    require(!ultima_story_leg(true,10,3281,1)&&!ultima_story_leg(true,10,1000,{}),
        "other areas and unknown movement cannot select the crater walking leg");
    require(!ultima_story_leg(true,20,1000,1)&&!ultima_story_leg(true,30,1000,2),
        "the native battle and reward retire the approach route");
}
void research_lab_requires_current_clearance_and_room() {
    using namespace chapter_six_lab;
    State state;
    const auto choose=[&](int phase, int area, Vec3 point) {
        return next_leg(phase, locate(area, point), state);
    };
    const Vec3 hall{800,0,10};
    require(!choose(6030,0,hall), "unreadable clearance cannot select a pickup or a locked passage");
    state.cards={false,false,false};
    require(choose(6030,0,hall)==LegId::Card1, "guide to the visible first card from the entrance hall");
    state.cards[0]=true;
    require(!choose(6030,0,hall), "unknown door state cannot select the far side");
    state.doors[0]=false;
    require(choose(6030,0,hall)==LegId::Door1, "guide to the native west door with the first card");
    state.doors[0]=true;
    require(choose(6030,0,hall)==LegId::WestWing, "open west door exposes the west exit");
    state.cards[1]=true;
    state.doors[1]=false;
    require(choose(6030,0,hall)==LegId::Door2, "a copied save with level 2 starts at the east door");
    state.cards[2]=true;
    state.doors[2]=true;
    require(choose(6030,0,hall)==LegId::NorthWing, "level 3 clearance leads through the north wing");
    require(!choose(6020,0,hall)&&!choose(6030,99,hall),
        "wrong phase and unknown walking section do not supply a lab leg");
    state.cards[1]=false;
    require(choose(6030,1,{100,-5900,10})==LegId::ContainersCorridor&&
        choose(6030,1,{1350,-5500,80})==LegId::Card2,
        "only the connected side of the west wing offers the card");
    require(choose(6030,3,{1690,-9300,10})==LegId::ContainersWarp, "west lab offers its own portal");
    state.cards[1]=true;
    state.doors[3]=false;
    require(choose(6030,1,{1350,-5500,80})==LegId::CardReturnDoor&&
        choose(6030,1,{100,-5900,10})==LegId::WestReturn, "the level 2 card sends each side through its reachable return");
}
void research_lab_follows_native_puzzle_changes() {
    using namespace chapter_six_lab;
    State state;
    const auto choose=[&](int area, Vec3 point) {return next_leg(6030,locate(area,point),state);};
    const Vec3 floor{1650,-16900,80};
    const Vec3 shelf{1700,-13700,310};
    const Vec3 fenced{-675,-13630,0};
    require(!choose(4,floor), "unreadable console state suppresses a speculative puzzle step");
    state.consoles={false,false,false};
    require(choose(4,floor)==LegId::ConsoleWest&&choose(6,shelf)==LegId::FencedLadderDown&&
        choose(4,fenced)==LegId::ConsoleFenced,
        "the current floor, shelf, and fenced area each supply a physically local step");
    state.consoles[0]=true;
    require(choose(4,floor)==LegId::ConsoleSouth, "an activated console falls out of the route");
    state.consoles[1]=true;
    require(choose(4,floor)==LegId::ShelfLadderUp, "the remaining console is reached from the shelf ladder");
    state.consoles[2]=true;
    require(choose(4,fenced)==LegId::FencedLadderUp&&choose(6,shelf)==LegId::ShelfLadderDown&&
        choose(4,floor)==LegId::CenterWarp, "return via the same shelf and let the active portal lead onward");
    require(warp_allowed(0,1)&&warp_allowed(1,1)&&!warp_allowed(2,1)&&!warp_allowed(3,1)&&
        !warp_allowed(0,0), "a physically adjacent warp must accept the chosen native side");
}
void research_lab_routes_each_portal_landing_and_elevator() {
    using namespace chapter_six_lab;
    require(walk_on_handoff(6030,11,12,"old|step:lab-lift-down","new|step:lab-jade-hall-door")&&
        walk_on_handoff(6030,12,12,"old|step:lab-jade-hall-door","new|step:lab-jade-exit")&&
        walk_on_handoff(6040,12,11,"old|step:lab-lift-up","new|step:lab-north-return"),
        "live lift and sliding door overlaps can move the player before auto-walk announces arrival");
    require(!walk_on_handoff(6030,11,11,"old|step:lab-lift-down","new|step:lab-jade-hall-door")&&
        !walk_on_handoff(6040,11,12,"old|step:lab-lift-down","new|step:lab-jade-hall-door")&&
        !walk_on_handoff(6030,11,12,"old|step:lab-lift-down","new|step:lab-jade-exit"),
        "a mismatched phase, area or next objective must not resume movement");
    State state;
    const auto choose=[&](int phase, int area, Vec3 point) {return next_leg(phase,locate(area,point),state);};
    constexpr std::array positions{Vec3{103,6150,-100}, Vec3{445,7566,-105}, Vec3{-607,9884,-105},
        Vec3{419,8783,-105}, Vec3{1536,8785,-105}, Vec3{1426,7650,-170}};
    constexpr std::array steps{LegId::EastWarp1,LegId::EastWarp2,LegId::EastWarp3,
        LegId::EastWarp4,LegId::EastWarp5,LegId::EastLadderUp};
    require(!choose(6030,7,positions[0]), "unknown clearance cannot decide whether to enter or leave the maze");
    state.cards[2]=false;
    for(std::size_t i=0;i<steps.size();++i)
        require(choose(6030,7,positions[i])==steps[i], "the portal maze selects a leg from the current ground pocket");
    require(choose(6030,8,{0,7000,1560})==LegId::EastUpperExit, "the upper catwalk leads to the card room");
    state.cards[2]=false;
    require(choose(6030,10,{-480,14500,112})==LegId::Card3, "the uncollected third card is the next goal");
    state.cards[2]=true;
    require(choose(6030,10,{-480,14500,112})==LegId::Card3Warp, "the card room's return portal becomes relevant");
    require(locate(12,{1576,19500,152},6040)==Place::LowerLift&&
        locate(12,{1576,19500,152},6030)==Place::LowerLabDoor,
        "the open door overlap leads onward in the current travel direction");
    const Vec3 return_shelf{1510,5880,320};
    require(!choose(6030,7,return_shelf), "an unreadable rope does not supply a climb");
    state.rope_lowered=false;
    require(choose(6030,7,return_shelf)==LegId::LowerRope, "the rolled ladder is approached for manual interaction");
    state.rope_lowered=true;
    require(choose(6030,7,return_shelf)==LegId::EastLadderDown&&
        choose(6030,7,positions[0])==LegId::EastReturn, "the lowered rope leads down before the entrance exit");
    require(choose(6030,11,{-800,19500,3160})==LegId::LabLiftDown&&
        choose(6030,12,{800,19500,160})==LegId::JadeHallDoor&&
        choose(6030,12,{1710,19500,160})==LegId::JadeLabExit&&
        choose(6030,13,{840,27299,110})==LegId::WhiteJade,
        "the lift landing and visible White Jade check remain separate steps");
    require(!choose(6030,11,{-160,19500,1600})&&!choose(6030,7,{640,7750,-180}),
        "a moving platform and an unverified portal pocket withhold a route");
    require(choose(6040,13,{840,27299,110})==LegId::JadeReturn&&
        choose(6040,12,{1710,19500,160})==LegId::JadeHallReturnDoor&&
        choose(6040,12,{800,19500,160})==LegId::LabLiftUp&&
        choose(6040,11,{-800,19500,3160})==LegId::NorthReturn&&
        choose(6040,0,{2700,0,10})==LegId::LeaveRuins,
        "the updated Elder objective exposes the verified local route out of the ruins");
}
void train_escape_selects_the_current_forward_door() {
    using chapter_four::escape_door;
    const std::array<Vec3,4> cars{{{0,-800,100},{0,1000,100},{0,5900,100},{0,10800,100}}};
    const std::array<int,4> doors{0,2,4,6};
    std::string previous;
    for(std::size_t car=0;car<cars.size();++car) {
        const auto next=escape_door(3120,1004,4030,cars[car]);
        require(next&&next->id==doors[car]&&next->point==doors[car],
            "the active escape uses the forward door in the player's own car");
        require(previous!=next->key,"each forward door has a new Story selection identity");
        previous=next->key;
    }
    require(!escape_door(3120,1004,4023,cars[0])&&!escape_door(3120,1004,4040,cars[3])&&
        !escape_door(1000,1004,4060,cars[0])&&!escape_door(3120,1003,4030,cars[0]),
        "escape doors expire when the pursuit ends and never replace other objectives");
    require(!escape_door(3120,1004,4030,{0,5300,100})&&
        !escape_door(3120,1004,4030,{0,15800,100})&&
        !escape_door(3120,1004,4030,{0,2000,500}),
        "between cars, past the escape door, or away from the car floor, no leg is inferred");
}
void dungeon_story_routes_to_the_current_side_of_the_key_gate() {
    using chapter_four::dungeon_passage;
    const std::array<std::pair<int,int>,4> rescue{{{2,4},{1,2},{3,6},{4,12}}};
    for(const auto [section,id]:rescue) {
        const auto passage=dungeon_passage(4180,section);
        require(passage&&passage->id==id,"the rescue objective leads toward the guarded wing");
    }
    const auto returning=dungeon_passage(4190,5);
    require(!dungeon_passage(4180,5)&&returning&&returning->id==5&&
        !dungeon_passage(4190,4)&&chapter_four::dungeon_castle.id==13,
        "the return passage appears after the jailer, and the locked gate is handled in its own room");
    require(!dungeon_passage(4170,4)&&!dungeon_passage(4200,5)&&!dungeon_passage(4180,-1),
        "a different objective or unknown dungeon section supplies no local passage");
}
void captain_story_stays_forward_along_the_hall() {
    using chapter_four::captain_room_side;
    require(captain_room_side({30270.836,5600,1282.15}),"the key scene returns the party inside the captain's quarters");
    require(!captain_room_side({29380.876,5590.224,1282.048})&&
        !captain_room_side({29353.89,4852.71,1282.15}),
        "the hall and its approach turn keep the throne room objective after leaving the quarters");
}
void factory_story_follows_the_native_conveyor_landings() {
    using chapter_four::factory_conveyor_leg;
    const std::array<std::pair<Vec3,int>,8> landings{{
        {{500,13695,102},7},{{1856,16250,402},16},{{1323,16949,400},17},{{1956,17450,402},4},
        {{1250,17650,402},5},{{1200,18256,402},8},{{2656,18850,402},13},{{3750,15744,402},53}
    }};
    std::string_view previous_instruction;
    for(const auto& [position,id]:landings) {
        const auto leg=factory_conveyor_leg(position,false);
        require(leg&&leg->id==id&&leg->pedestal==(id==53),"each native landing advances the conveyor route");
        require(leg->instruction!=previous_instruction,"the next conveyor is announced when its landing changes");
        previous_instruction=leg->instruction;
    }
    const auto returning=factory_conveyor_leg(landings.back().first,true);
    const auto hall=factory_conveyor_leg({2850,16050,402},true);
    require(returning&&returning->id==14&&hall&&hall->id==12&&
        !factory_conveyor_leg(landings.front().first,true),"the lowered bridge changes Story to the hall return");
    const auto ramp=factory_conveyor_leg({2656,17447,802},false);
    require(ramp&&ramp->id==13,"the raised platform keeps the same conveyor target while climbing");
    require(!factory_conveyor_leg({1856,16250,1300},false),"walkways on another floor do not share conveyor targets");
}
void factory_rotation_guidance_uses_the_current_deck_angle() {
    using chapter_four::factory_rotation_turns;
    require(factory_rotation_turns(90.,180.)==1&&factory_rotation_turns(-180.,-90.)==1,
        "the starting decks each need one quarter turn");
    require(factory_rotation_turns(-90.,180.)==3&&factory_rotation_turns(-180.,180.)==0,
        "an extra turn changes the instruction and a wrapped aligned yaw is already connected");
    require(!factory_rotation_turns(135.,180.),"a moving deck cannot be reported as settled");
}
void forge_story_changes_after_the_lift_ride() {
    using namespace chapter_two;
    const auto lift=forge_entrance_lift({580.,0.,95.15});
    const auto ramp=forge_entrance_lift({3014.,-1456.,1.});
    require(lift&&ramp&&lift->lift==7&&ramp->lift==7&&lift->call<0,
        "the Forge entrance and catwalk direct Story to the native lift");
    require(forge_at_lower_dock(7,{4000.,-800.,-2017.})&&
        lift_step(*lift,{true,true,false,false,false})==LiftStep::Unavailable,
        "a lift at the lower dock cannot be boarded from the entrance");
    require(!forge_entrance_lift({4289.,-550.,-1910.})&&!forge_entrance_lift({6920.,-810.,-1894.}),
        "after the descent, Story uses the lower walking route");
}
void wind_shrine_landing_steps() {
    using namespace chapter_two;
    require(!wind_leg(3060,1002,2130,0,{100,37000,100})&&
        !wind_leg(3070,1002,2120,0,{100,37000,100})&&
        !wind_leg(3070,1001,2130,0,{100,37000,100}),
        "Wind lifts require the active, local Chapter 2 objective");
    auto leg=wind_leg(3070,1002,2130,0,{100,37000,100});
    require(leg&&leg->lift==71&&leg->call==55&&leg->floor==0,"entrance directs to the first call pedestal");
    require(lift_step(*leg,{true,true,false,false,true})==LiftStep::Call,"guide to the call control while the lift is away");
    require(lift_step(*leg,{true,true,true,true,true})==LiftStep::Board,"board only the docked lift");
    require(lift_step(*leg,{true,true,true,false,true})==LiftStep::Wait,"withhold the approach while the boarding volume is off");
    require(lift_step(*leg,{true,true,false,true,true,true})==LiftStep::Wait,"do not offer a moving platform or its control");
    require(lift_step(*leg,{true,true,false,false,false})==LiftStep::Unavailable&&
        lift_step(*leg,{false,false,false,false,true})==LiftStep::Unavailable,
        "a stale pedestal or an unverified linked lift cannot authorize a route");
    require(wind_leg(3070,1002,2130,3,{7240,37000,2900})->lift==69&&
        wind_leg(3070,1002,2130,3,{9590,39400,3300})->lift==72&&
        wind_leg(3070,1002,2130,3,{13780,37500,3290})->call==54,
        "the upper walkway is split by a lift and uses the upper call pedestal");
    require(wind_leg(3070,1002,2130,1,{13600,37000,1300})->lift==70&&
        wind_leg(3070,1002,2130,1,{13700,40200,2490})->lift==68&&
        wind_leg(3070,1002,2130,5,{9100,40200,1300})->lift==73&&
        wind_leg(3070,1002,2130,4,{10400,40200,5295})->lift==41,
        "the lower and west crossings lead to the summit lift, then to the chamber");
    require(wind_leg(3070,1002,2130,4,{13331,37000,5311})->lift==72&&
        wind_leg(3070,1002,2130,4,{13660,38200,5310})->floor==2,
        "the top chest landing leads back to its own walkway elevator");
    require(wind_leg(3070,1002,2130,4,{14025,43400,4900})->lift==74,
        "the isolated treasure balcony returns down before going to the chamber");
    require(!wind_leg(3070,1002,2130,6,{200,0,110}),"the chamber approach has ended after the final lift");
}
void mobliz_escape_steps() {
    using namespace chapter_two;
    const Vec3 upper{418,13100,1730},ground{-800,12000,100},entrance{3300,-4800,100};
    EscapeFacts facts;
    require(escape_step(3061,1002,2090,3,{428,5412,100},facts)==EscapeStep::None&&
        escape_step(3061,1002,2095,3,{428,5412,100},facts)==EscapeStep::Rooftop,
        "the return elevator is a Story leg only after the escape begins");
    facts.power_failure=true;
    require(escape_step(3060,1002,2095,1,{6800,12000,902},facts)==EscapeStep::PowerFailure,
        "the first event remains the target from the middle deck while the route checks the connecting stairs");
    require(escape_step(3060,1002,2095,2,upper,facts)==EscapeStep::PowerFailure,
        "follow the current failure scene before exposing the levers");
    facts={};facts.fence=true;
    require(escape_step(3060,1002,2095,2,upper,facts)==EscapeStep::Fence,
        "the fence must open before Story can list the bank");
    facts={};facts.levers=true;
    require(escape_step(3060,1002,2095,2,upper,facts)==EscapeStep::LeverBank,
        "the live lever bank is exposed as a set of choices");
    facts.restored=true;facts.entrance_blockade=true;
    require(escape_step(3060,1002,2095,2,upper,facts)==EscapeStep::RestoredLift&&
        escape_step(3060,1002,2095,0,ground,facts)==EscapeStep::EntrancePassage&&
        escape_step(3060,1002,2095,4,entrance,facts)==EscapeStep::EntranceBlockade,
        "the restored lift, passage and entrance discovery are distinct steps");
    facts.entrance_blockade=false;facts.cargo_discovery=true;
    require(escape_step(3060,1002,2095,4,entrance,facts)==EscapeStep::None,
        "a cargo trigger in another section does not establish that the blockade scene was seen");
    facts.return_passage=true;facts.cargo_discovery=false;
    require(escape_step(3060,1002,2095,4,entrance,facts)==EscapeStep::ReturnPassage,
        "the seen blockade gives a return route even while the cargo overlap is inactive across the passage");
    facts.cargo_discovery=true;
    require(escape_step(3060,1002,2095,4,entrance,facts)==EscapeStep::ReturnPassage&&
        escape_step(3060,1002,2095,0,ground,facts)==EscapeStep::CargoDiscovery,
        "after the blockade, Story goes back through the passage to the cargo lift");
    require(escape_step(3060,1002,2100,0,ground,facts)==EscapeStep::None,
        "the cargo encounter target expires when the timed objective ends");
    facts.cargo_discovery=false;
    require(escape_step(3060,1002,2095,0,ground,facts)==EscapeStep::None,
        "the native encounter handoff must not invent a route to the platform below");
}
void cave_story_tracks_the_current_bank() {
    using namespace chapter_three;
    require(cave_gate(3030,0,{0,0,100})->id==0,"the lower entrance leads to the first pool");
    const auto pool=cave_pool(5,{90,11200,100});
    require(pool&&pool->pedestal==36&&pool->boat==44&&!cave_gate(3030,5,{90,11200,100}),
        "the first pool entrance needs its pedestal and boat before the far bank");
    require(cave_gate(3030,5,{2360,11650,102})->id==5,"the far bank leads to the next pool");
    require(!cave_gate(3030,9,{105,67317,162})&&cave_gate(3030,9,{595,67327,162})->id==12,
        "only the main third-pool landing has a walking route to the upper passage");
    const auto chamber_return=cave_gate(3040,4,{408,17513,102});
    require(chamber_return&&chamber_return->id==15&&chamber_return->point==8,
        "after the Water Maiden fight Story first leads out of her chamber");
    require(cave_pool(8,{380,39910,100})->pedestal==35,"the second pool has its own pedestal");
    const auto upper=cave_gate(3030,3,{2550,1480,902});
    require(upper&&upper->id==14&&upper->event_only,"the upper entrance leads to the active Water Maiden event");
    require(!cave_gate(3040,3,{2550,1480,902})&&cave_gate(3040,3,{0,0,100})->id==9&&
        cave_gate(3085,3,{0,0,100})->id==16,"later visits have distinct current exit and lake legs");
}
void olderion_return_routes_follow_the_current_side() {
    using namespace chapter_three;
    const Vec3 lake{4200,5760,462},amore_south{3707,-525,420},shrine{6307,-1715,165},
        waterfall_south{1887,-445,110};
    const auto lake_gate=world_gate(3100,2081,lake);
    const auto cave_north=world_gate(3110,2070,lake);
    require(lake_gate&&lake_gate->id==43&&lake_gate->destination==2081&&
        cave_north&&cave_north->id==23&&cave_north->destination==3080&&cave_north->point==13,
        "the Lake Dorr plateau takes the lake approach before the scene and the north cave entrance on return");
    require(!world_gate(3110,2070,waterfall_south)&&!world_gate(3110,3100,lake)&&
        !world_gate(3100,2081,{4200,5760,-200}),
        "the plateau legs require the live objective and a position on that side");
    const auto cave_south=world_gate(3110,2070,{1646,4169,240});
    require(cave_south&&cave_south->id==19&&cave_south->destination==2070&&
        !world_gate(3110,2070,{1646,4169,420}),
        "the south cave return selects Olderion on the lower road");
    require(world_gate(3150,1000,amore_south)->id==24&&!world_gate(3150,1000,shrine)&&
        world_gate(3190,2070,shrine)->id==25&&world_gate(3190,2070,amore_south)->id==21&&
        !world_gate(3190,2070,waterfall_south),
        "the same Amore shore points forward before the shrine and back through Waterfall Way afterward");
    const auto waterfall_road=world_gate(3190,2070,{1887,-446,11});
    require(waterfall_road&&waterfall_road->id==19&&waterfall_road->destination==2070&&
        !world_gate(3190,3110,{1887,-446,11}),
        "the lower return road from Waterfall Way selects the Olderion entrance for the active return objective");
    require(cave_return_ladder(3110,1,{2770,-9200,1885})==3&&
        cave_return_ladder(3110,7,{1610,-8850,1205})==2&&
        cave_return_ladder(3110,1,{1210,-8800,805})==1&&
        !cave_return_ladder(3100,1,{2770,-9200,1885}),
        "return from Lake Dorr descends the current ladder deck");
    const auto chamber=cave_return_gate(3110,1,{850,-9750,205});
    const auto passage=cave_return_gate(3110,6,{2900,-4950,-615});
    const auto entrance=cave_return_gate(3110,3,{1300,-900,85});
    require(chamber&&chamber->id==3&&chamber->point==12&&passage&&passage->id==17&&passage->point==10&&
        entrance&&entrance->id==9&&entrance->point==3081&&!cave_return_gate(3110,1,{2770,-9200,1885}),
        "each return passage stays on its own deck and leads toward Olderion");
}
void water_shrine_routes_follow_water_and_landings() {
    using namespace chapter_three;
    const auto* middle=water_shrine_exit_label(5,3110,8);
    const auto* right=water_shrine_exit_label(6,3110,9);
    require(middle&&std::string_view(middle)=="Middle channel to the second boat room"&&
        right&&std::string_view(right)=="Right channel to the second boat room"&&
        !water_shrine_exit_label(5,3110,9)&&!water_shrine_exit_label(6,1000,9),
        "the shrine describes each boat passage only for its active entry point");
    const auto* entrance=exit_label(3080,0,3080,1);
    const auto* side=exit_label(3080,7,3080,10004);
    require(entrance&&std::string_view(entrance)=="Passage from the entrance to the first pool"&&
        side&&std::string_view(side)=="Passage to the third pool side chamber"&&
        !exit_label(3080,7,3080,10002),
        "the cave labels the current local passage and keeps the separate raft pool distinct");
    require(shrine_hall_water(45)==HallWater::High&&shrine_hall_water(-1655)==HallWater::FirstDrop&&
        shrine_hall_water(-1885)==HallWater::SecondDrop&&shrine_hall_water(-6485)==HallWater::Drained&&
        shrine_hall_water(-2100)==HallWater::Unknown&&shrine_hall_water(-6455)==HallWater::Unknown,
        "the hall resolves only settled authored water heights");
    require(shrine_room_water(73,530)==RoomWater::High&&shrine_room_water(73,130)==RoomWater::Low&&
        shrine_room_water(74,-260)==RoomWater::Low&&shrine_room_water(74,132)==RoomWater::High&&
        shrine_room_water(74,-10)==RoomWater::Unknown&&shrine_room_water(75,132)==RoomWater::Unknown,
        "the two rooms have distinct high and low surfaces");
    const Vec3 hall{-700,33540,-1500},boat_bank{750,43350,225},crate_near{50,59250,200},
        crate_far{1180,61350,200},shrine_tower{-870,12090,220},west_dock{-2365,11442,220};
    const auto crate_entry=water_shrine_gate(3180,3,hall,HallWater::FirstDrop,RoomWater::Unknown);
    const auto basin_entry=water_shrine_gate(3180,3,hall,HallWater::SecondDrop,RoomWater::Unknown);
    require(crate_entry&&crate_entry->id==11&&basin_entry&&basin_entry->id==16&&
        !water_shrine_gate(3180,3,hall,HallWater::Unknown,RoomWater::Unknown),
        "each drop reveals its own hall passage only while that water level is established");
    require(water_shrine_gate(3180,7,boat_bank,HallWater::FirstDrop,RoomWater::Unknown)->id==10&&
        !water_shrine_gate(3180,7,boat_bank,HallWater::High,RoomWater::Unknown),
        "the boat-room walking exit becomes the return leg after the first pedestal");
    require(shrine_large_pedestal(9,{310,50450,205},HallWater::High)==56&&
        !shrine_large_pedestal(9,{310,52100,210},HallWater::High)&&
        shrine_large_pedestal(10,crate_far,HallWater::FirstDrop)==57&&
        !shrine_large_pedestal(10,crate_near,HallWater::FirstDrop)&&
        shrine_large_pedestal(14,{-440,12250,620},HallWater::SecondDrop)==55,
        "large pedestals are offered only from their own current platform");
    require(shrine_ladder(1,hall,HallWater::FirstDrop,RoomWater::Unknown)->id==2&&
        shrine_ladder(2,hall,HallWater::FirstDrop,RoomWater::Unknown)->id==30&&
        shrine_ladder(4,hall,HallWater::Drained,RoomWater::Unknown)->id==1&&
        !shrine_ladder(4,hall,HallWater::SecondDrop,RoomWater::Unknown),
        "the central stairs ladder is gated by the lowest live water level");
    require(shrine_ladder(13,shrine_tower,HallWater::SecondDrop,RoomWater::Low)->id==76&&
        !shrine_ladder(13,west_dock,HallWater::SecondDrop,RoomWater::Low)&&
        !shrine_ladder(13,shrine_tower,HallWater::SecondDrop,RoomWater::High),
        "the tower ladder is local to its dry landing");
    const Vec3 basin_pedestal{2035,13886,602};
    const Vec3 basin_detour{1680,12114,102.15};
    require(shrine_basin_east_approach(15,basin_detour)&&
        shrine_basin_east_approach(13,{2143.62,14943.62,202.15})&&
        shrine_basin_east_approach(13,{2038.668,15270.151,498.684})&&
        !shrine_basin_east_approach(13,shrine_tower)&&
        !shrine_basin_east_approach(13,west_dock),
        "the east pedestal remains a Story step from the lower stairs and east chest alcove");
    const auto detour_exit=water_shrine_gate(3180,15,basin_detour,HallWater::Drained,RoomWater::Low);
    require(detour_exit&&detour_exit->id==4&&
        !water_shrine_gate(3180,15,basin_detour,HallWater::Drained,RoomWater::High),
        "the east alcove rejoins the dry exit only after the hall is drained");
    const auto basin_exit=water_shrine_gate(3180,14,basin_pedestal,HallWater::Drained,RoomWater::Low);
    require(basin_exit&&basin_exit->id==4&&basin_exit->point==16&&
        !water_shrine_gate(3180,14,basin_pedestal,HallWater::Drained,RoomWater::High),
        "the open basin return is selectable from the upper pedestal after lowering the water");
    const auto boss=water_shrine_gate(3180,6,{465,31683,-6400},HallWater::Drained,RoomWater::Unknown);
    require(boss&&boss->id==17&&boss->destination==3110&&boss->point==19&&boss->event_only&&
        !water_shrine_gate(3190,6,{465,31683,-6400},HallWater::Drained,RoomWater::Unknown),
        "the boss approach expires when the return objective begins");
}
void shrine_bridges_require_current_water_and_aligned_support() {
    using namespace chapter_three;
    const auto push_side=shrine_crate_push_side({740,60650,-225});
    require(push_side&&push_side->x==970&&push_side->y==60650&&
        shrine_crate_aligned({-160,60650,-225})&&!shrine_crate_push_side({-160,60650,-225})&&
        !shrine_crate_push_side({740,60650,130})&&!shrine_crate_push_side({740,60700,-225}),
        "the loose crate approach requires the live lowered crate on its push lane and ends when it lines up");
    const auto crate_out=shrine_bridge_leg(10,{-160,59900,200},HallWater::FirstDrop,RoomWater::High);
    const auto crate_back=shrine_bridge_leg(10,{-160,60840,200},HallWater::SecondDrop,RoomWater::High);
    require(crate_out&&crate_out->bridge==ShrineBridge::CrateRoom&&!crate_out->returning&&
        crate_back&&crate_back->bridge==ShrineBridge::CrateRoom&&crate_back->returning&&
        !shrine_bridge_leg(10,{-160,59900,200},HallWater::FirstDrop,RoomWater::Low),
        "the crate room bridge follows the active water and Story stage in both directions");
    const auto first=shrine_bridge_leg(14,{1855,13600,600},HallWater::SecondDrop,RoomWater::High);
    const auto second=shrine_bridge_leg(14,{1855,12295,600},HallWater::SecondDrop,RoomWater::High);
    const auto back_second=shrine_bridge_leg(14,{-920,11348,600},HallWater::Drained,RoomWater::High);
    const auto back_first=shrine_bridge_leg(14,{260,11348,600},HallWater::Drained,RoomWater::High);
    require(first&&first->bridge==ShrineBridge::BasinLong&&second&&second->bridge==ShrineBridge::BasinShort&&
        back_second&&back_second->bridge==ShrineBridge::BasinShort&&back_second->returning&&
        back_first&&back_first->bridge==ShrineBridge::BasinLong&&back_first->returning&&
        !shrine_bridge_leg(13,{1855,13600,200},HallWater::SecondDrop,RoomWater::High),
        "the basin chooses its current mandatory row and excludes the lower dock and optional chest route");
    const auto& bridge=shrine_bridge_spec(ShrineBridge::CrateRoom);
    std::vector<ShrineCrateBounds> crates;
    for(const auto& anchor:bridge.crates)crates.push_back(anchor.movable_id>=0?
        ShrineCrateBounds{{anchor.x,anchor.y,30},{78,78,72},true}:
        ShrineCrateBounds{{anchor.x,anchor.y,98},{64,64,4},true});
    require(shrine_crate_supports(bridge,crates),"the current colliding crates meet the authored row");
    auto changed=crates;
    changed.back().center.x=740;
    require(!shrine_crate_supports(bridge,changed),"a loose crate off the row cannot authorize a crossing");
    changed=crates;
    changed[2].collision=false;
    require(!shrine_crate_supports(bridge,changed),"a hidden or non-colliding crate cannot authorize a crossing");
    changed=crates;
    changed[2].center.z-=170;
    require(!shrine_crate_supports(bridge,changed),"a submerged crate cannot authorize a crossing");
    changed=crates;
    changed[2].half.y=35;
    require(!shrine_crate_supports(bridge,changed),"unmatched geometry leaving a wide gap cannot authorize a crossing");
}
void opening_continuations_from_entry() {
    const OpeningContinuationEvidence first{0,{2,0},"C01_001B","C01_001B","C01_001B",{10,20,0},true,true,true};
    const OpeningContinuationEvidence second{1,{2,1},"C01_001D","C01_001D_Encount","C01_001D_Encount",{30,40,0},true,true,true};
    std::array candidates{second,first};
    require(eligible_opening_continuations(1,10040,candidates)==std::vector<std::size_t>({1,0}),
        "the opening must expose every enabled audited continuation from entry in authored order, independently of camera or prior sight");
    require(eligible_opening_continuations(2,10040,candidates).empty()&&eligible_opening_continuations(1,10041,candidates).empty(),
        "the exact opening fallback cannot authorize another chapter or map");
    for(int guard=0;guard<10;++guard) {
        auto changed=first;
        if(guard==0)changed.current_registered_actor=false;
        if(guard==1)changed.active=false;
        if(guard==2)changed.overlap_enabled=false;
        if(guard==3)changed.condition="future";
        if(guard==4)changed.event="C01_001F_Encount";
        if(guard==5)changed.matched_event.clear();
        if(guard==6)changed.key.type=1;
        if(guard==7)changed.key.id=1;
        if(guard==8)changed.unique_id=3;
        if(guard==9)changed.position.x=std::numeric_limits<double>::infinity();
        const std::array one{changed};
        require(eligible_opening_continuations(1,10040,one).empty(),
            "foreign, inactive, collision-disabled, condition-false, unaudited or nonfinite continuations must stay unavailable");
    }
    std::array duplicates{first,first,second};
    require(eligible_opening_continuations(1,10040,duplicates)==std::vector<std::size_t>({2}),
        "two actors resolving the same authored ID are ambiguous; do not choose one by proximity");
    duplicates[0].position.x=std::numeric_limits<double>::quiet_NaN();
    require(eligible_opening_continuations(1,10040,duplicates)==std::vector<std::size_t>({2}),
        "a registered duplicate with an unreadable position must still make its identity ambiguous");
    candidates[1].active=false;
    require(eligible_opening_continuations(1,10040,candidates)==std::vector<std::size_t>({0}),
        "a completed continuation must disappear without blocking another currently enabled continuation");
}
void opening_section_continuation() {
    OpeningContinuationEvidence far{2,{2,2},"C01_001F","C01_001F_Encount","C01_001F_Encount",{17642,104925,232},true,true,true,false};
    const std::array candidates{far};
    require(eligible_opening_continuations(1,10040,candidates).empty(),"a staged event outside the current walking section is not a local walking goal");
    require(opening_needs_next_section(1,10040,candidates),"the staged continuation requires the matching scene's next Battlefield section");
    auto next=far;next.unique_id=6;next.key={2,6};next.position={17500,1450,232};next.in_walking_section=true;
    const std::array next_map{next};
    require(eligible_opening_continuations(1,10041,next_map)==std::vector<std::size_t>{0},"the same native scene resumes at its walkable trigger in the next map");
    require(eligible_opening_continuations(2,10041,next_map).empty(),"the later chapter's alternate event cannot borrow this opening rule");
    auto local=far;local.unique_id=1;local.key={2,1};local.condition="C01_001D";local.event=local.matched_event="C01_001D_Encount";local.in_walking_section=true;
    const std::array unfinished{local,far};
    require(!opening_needs_next_section(1,10040,unfinished),"an unfinished local scene retains priority over the onward exit");
    const std::array ambiguous_local{local,local,far};
    require(!opening_needs_next_section(1,10040,ambiguous_local),"an ambiguous earlier scene cannot authorize the onward exit");
}
StoryCandidate authorized_candidate(const char* id,ObjectKey key,bool direct=true) {
    StoryCandidate candidate;candidate.key=key;candidate.direct=direct;
    candidate.destination.id=id;candidate.destination.label="Story destination";
    candidate.destination.disclosed=true;candidate.destination.local=true;
    return candidate;
}
void partial_candidate_read_failure() {
    std::vector<StoryCandidate> candidates;
    auto first=capture_story_candidate(authorized_candidate("first",{1,10}),[](StoryDestination& destination) {
        destination.position=Vec3{10,20,0};destination.actor_available=true;return true;
    });
    require(first.has_value(),"a verified candidate must be retained");
    candidates.push_back(std::move(*first));
    auto unreadable=capture_story_candidate(authorized_candidate("second",{1,11}),[](StoryDestination& destination)->bool {
        destination.position=Vec3{99,99,0};destination.actor_available=true;destination.interactable=true;
        destination.actor_id="stale.actor";destination.actor_type=L"stale.class";
        throw std::runtime_error("The story target position could not be read.");
    });
    require(unreadable.has_value(),"an authorized unreadable target must remain selectable");
    candidates.push_back(std::move(*unreadable));
    auto result=finalize_story_candidates(std::move(candidates));
    require(result.size()==2&&result[0].position&&result[0].position->x==10&&result[0].actor_available,
        "one actor read failure must retain another independently verified destination");
    require(result[1].id=="second"&&result[1].label=="Story destination"&&result[1].disclosed&&!result[1].position&&
            !result[1].actor_available&&!result[1].interactable&&result[1].actor_id.empty()&&result[1].actor_type.empty()&&
            result[1].unavailable_reason=="The story target position could not be read.",
        "an unreadable candidate keeps only its authorized generic selection and specific failure reason");
    require(!capture_story_candidate(authorized_candidate("inactive",{1,12}),[](StoryDestination&){return false;}),
        "positively inactive native candidates must still be omitted");
}
void unreadable_duplicate_stays_ambiguous() {
    std::vector<StoryCandidate> candidates;
    auto first=capture_story_candidate(authorized_candidate("one",{1,42}),[](StoryDestination& d) {
        d.position=Vec3{1,2,3};d.actor_available=true;return true;
    });
    require(first.has_value(),"a verified candidate must be retained");
    candidates.push_back(std::move(*first));
    auto duplicate=capture_story_candidate(authorized_candidate("two",{1,42}),[](StoryDestination&)->bool {
        throw std::runtime_error("The story target position could not be read.");
    });
    require(duplicate.has_value(),"an authorized unreadable duplicate must remain part of identity validation");
    candidates.push_back(std::move(*duplicate));
    auto other=capture_story_candidate(authorized_candidate("other",{2,42}),[](StoryDestination& d) {
        d.position=Vec3{3,4,5};d.actor_available=true;return true;
    });
    require(other.has_value(),"another verified typed key must be retained");
    candidates.push_back(std::move(*other));
    auto result=finalize_story_candidates(std::move(candidates));
    require(result.size()==3&&!result[0].position&&!result[1].position&&!result[0].actor_available&&!result[1].actor_available&&
            result[0].unavailable_reason.find("More than one")!=std::string::npos&&
            result[1].unavailable_reason.find("More than one")!=std::string::npos,
        "a direct typed-key duplicate remains ambiguous even when one candidate has no readable coordinates");
    require(result[2].position&&result[2].actor_available,"another typed key remains independently routeable");
}
void linked_story_exit_uses_one_route() {
    const auto exit=[](const char* id,int key,const char* actor) {
        auto c=authorized_candidate(id,{2,key},false);
        c.destination.exit=true;
        c.destination.actor_available=true;
        c.destination.actor_id=actor;
        return c;
    };
    auto result=finalize_story_candidates({exit("gate",1,"physical-gate"),
        exit("map landmark",2,"physical-gate"),exit("other exit",3,"second-gate")});
    require(result.size()==2&&result[0].id=="gate"&&result[1].id=="other exit",
        "aliases of the same verified activation volume share one Story entry");
}
void opening_menu_capture_keeps_epoch() {
    std::array evidence{OpeningContinuationEvidence{0,{2,0},"C01_001B","C01_001B","C01_001B",{10,20,0},true,true,true}};
    StorySnapshot base;base.ready=true;base.world="world";base.player="pawn";base.map_id=10040;
    base.objective_id="chapter-one";base.objective="Chapter 1";base.destination_epoch="filtered:empty";
    const auto capture=[&](std::string& epoch) {
        epoch=opening_destination_epoch(epoch,1,10040,evidence);
        std::vector<StoryDestination> destinations;
        for(const auto index:eligible_opening_continuations(1,10040,evidence)) {
            StoryDestination d;d.id="opening:"+std::to_string(evidence[index].unique_id);d.label="Story continuation";
            d.position=evidence[index].position;d.disclosed=true;d.local=true;d.actor_available=true;
            destinations.push_back(std::move(d));
        }
        return destinations;
    };
    auto field=base;field.field_control=true;capture_opening_story(field,capture);
    auto menu=base;menu.field_control=false;capture_opening_story(menu,capture);
    require(!field.destinations.empty()&&menu.destinations.size()==field.destinations.size()&&
            menu.destinations[0].id==field.destinations[0].id&&menu.destination_epoch==field.destination_epoch,
        "opening eligibility and its epoch must survive a menu while the same native pawn/world/chapter remains valid");
    evidence[0].overlap_enabled=false;
    auto disabled=base;disabled.field_control=false;capture_opening_story(disabled,capture);
    require(disabled.destinations.empty()&&disabled.destination_epoch!=field.destination_epoch,
        "an actual native eligibility change during a menu must still revoke the opening set");
    auto missing=base;missing.world.clear();capture_opening_story(missing,capture);
    require(missing.destinations.empty()&&missing.destination_epoch==base.destination_epoch,
        "a missing native context cannot invoke opening fallback capture");
}
void opening_overlap_rules() {
    OverlapEvidence e{true,true,true,true,1,3,1,2};
    require(enabled_overlap(e),"a query-only logic volume overlapping a player that blocks its channel must be eligible");
    e.trigger_response=2;e.player_response=1;
    require(enabled_overlap(e),"the reverse block/overlap response pair also generates overlap");
    for(int guard=0;guard<10;++guard) {
        e={true,true,true,true,1,3,1,2};
        if(guard==0)e.owned_components=false;
        if(guard==1)e.actors_enabled=false;
        if(guard==2)e.trigger_generates=false;
        if(guard==3)e.player_generates=false;
        if(guard==4)e.trigger_mode=0;
        if(guard==5)e.player_mode=2;
        if(guard==6)e.trigger_response=0;
        if(guard==7)e.player_response=0;
        if(guard==8)e.trigger_response=2;
        if(guard==9)e.player_response=3;
        require(!enabled_overlap(e),"disabled, physics-only, ignored, blocking-only or unreadable overlap state cannot activate Story");
    }
}
PointEvidence point() {return {{1,42},{10,20,30},true,true,true,true,true,CoordinateSpace::World,DestinationSource::FilteredMainQuest};}
void native_array_bounds() {
    std::array<int,8> data{};
    require(valid_native_array(data.data(),2,8,128),"valid bounded native arrays must be accepted");
    require(valid_native_array(nullptr,0,0,128),"an empty native list is valid input");
    for(const auto values:std::array<std::array<int,2>,6>{{{-1,2},{3,2},{129,129},{0,-1},{1,0},{0,65537}}})
        require(!valid_native_array(data.data(),values[0],values[1],128),"negative, inconsistent or oversized native arrays must fail");
    require(!valid_native_array(nullptr,1,1,128)&&!valid_native_array(nullptr,0,8,128),
        "a missing allocation must not authorize reading native elements");
    require(!valid_native_array(data.data(),0,0,128),"a non-null allocation with zero capacity is inconsistent");
}
void active_key_validation() {
    require(valid_object_key({1,42})&&valid_object_key({3,0})&&valid_object_key({6,99}),"verified native object kinds and nonnegative IDs must remain usable");
    require(!valid_object_key({0,42})&&!valid_object_key({7,42})&&!valid_object_key({1,-1}),
        "None, unknown object kinds and negative object IDs must not become destinations");
}
struct Node {enum Kind{Object,World,Level} kind{Object};Node* outer{};Node* owning_world{};};
struct NodeAccess {
    bool valid(Node* n)const{return n!=nullptr;}
    bool is_world(Node* n)const{return n->kind==Node::World;}
    bool is_level(Node* n)const{return n->kind==Node::Level;}
    Node* level_world(Node* n)const{return n->owning_world;}
    Node* outer(Node* n)const{return n->outer;}
};
void current_world_scope() {
    Node a{Node::World},b{Node::World},package,level{Node::Level,&package,&a};
    Node direct{Node::Object,&a},actor{Node::Object,&level},foreign{Node::Object,&b};
    const auto world=[](Node* n){return resolved_world(n,NodeAccess{});};
    require(world(&direct)==&a&&world(&actor)==&a,"both direct-world subsystems and level-owned actors must resolve to the current world");
    std::array<Node*,2> candidates{&actor,&foreign};
    auto found=unique_world_member<Node>(candidates,&a,world);
    require(found.object==&actor&&!found.ambiguous,"current-world selection must use resolved ownership rather than a direct-outer assumption");
    candidates[1]=&direct;found=unique_world_member<Node>(candidates,&a,world);
    require(!found.object&&found.ambiguous,"multiple current-world managers must be rejected rather than selecting the first");
    level.owning_world=nullptr;require(!world(&actor),"an unreadable Level.OwningWorld must fail closed");
    Node cycle;cycle.outer=&cycle;require(!world(&cycle),"malformed outer cycles must be bounded");
}
void destination_identity_changes() {
    const std::array<FilteredPoint,3> points{{{0,0,3,true,{3,9}},{0,0,1,true,{1,2}},{0,0,1,true,{1,2}}}};
    const std::array<FilteredPoint,2> reordered{{points[1],points[0]}};
    const auto first=filtered_destination_epoch(std::span<const FilteredPoint>(points));
    require(first==filtered_destination_epoch(std::span<const FilteredPoint>(reordered)),
        "reordering and duplicate native destinations must not create false objective changes");
    auto changed_maps=reordered;changed_maps[0].map_id=7;
    require(first!=filtered_destination_epoch(std::span<const FilteredPoint>(changed_maps)),
        "a same-text objective with different filtered map IDs must revoke its earlier destination identity");
    auto changed_keys=reordered;changed_keys[0].object.id=8;
    require(first!=filtered_destination_epoch(std::span<const FilteredPoint>(changed_keys)),
        "a same-text objective with different filtered main keys must change identity");
    require(first!=filtered_destination_epoch({}),
        "an unavailable destination list must never reuse an authorized signature");
}
void enterprise_radar_searches() {
    using State=RadarSearch::State;
    constexpr std::array steps{0,10,11,12,13,14,20,21,22,23,24,30,31};
    std::array<std::optional<bool>,717> flags{};
    flags.fill(false);
    const auto flag=[&](int i){return flags.at(i);};
    require(radar_search(30,0,flag).state==State::Unavailable,"no tutorial or locked treasures");
    flags[702]=true;
    require(radar_search(20,0,flag).number==1,"initial radar before the first upgrade");
    for(int i=0;i<13;++i) {
        const int tier=i<5?30:i<9?40:50;
        const auto search=radar_search(tier,steps[i],flag);
        require(search.state==State::Active&&search.number==i+1&&search.region&&
            search.area.x!=0&&search.area.y!=0,"exactly the current search has an area");
        require(search.offshore==(i==0||i==1||i==5||i==7||i==8||i==10),
            "the guide distinguishes coastal searches from land and open sea");
        flags[704+i]=std::nullopt;
        require(radar_search(tier,steps[i],flag).state==State::Unavailable,"missing collected flag");
        flags[704+i]=true;
        require(radar_search(tier,steps[i],flag).state==State::Unavailable,"old scan expires at pickup");
        if(i==4||i==8)require(radar_search(tier,steps[i+1],flag).state==State::Upgrade,
            "the next search waits for the upgrade");
    }
    require(radar_search(50,32,flag).state==State::Complete,"all 13 collected");
    require(radar_search(40,32,flag).state==State::Unavailable,"mismatched radar tier");
}
void minimap_marker_gates() {
    constexpr auto esper=L"Field.Object.Interact.Type.MythicalBeast";
    require(ifrit_speaker_available(0)&&ifrit_speaker_available(10)&&
        !ifrit_speaker_available({})&&!ifrit_speaker_available(20),"Ifrit speaker limited to the active rumor");
    require(revealed_ifrit_pin(1000,5,2,esper,10)&&!revealed_ifrit_pin(1000,5,2,esper,0)&&
        !revealed_ifrit_pin(1000,5,2,esper,20)&&!revealed_ifrit_pin(1000,5,2,esper,{})&&
        !revealed_ifrit_pin(1000,5,3,esper,10)&&!revealed_ifrit_pin(1000,5,2,L"",10)&&
        !revealed_ifrit_pin(2110,5,2,esper,10),"only the current world map volcano rumor pin");
    constexpr auto landmark=L"Field.Object.Interact.Type.Landmark";
    require(flight_world_landmark(true,1000,6,landmark,true),
        "a hidden minimap can still have world destinations in flight");
    require(!flight_world_landmark(false,1000,6,landmark,true)&&!flight_world_landmark(true,2140,6,landmark,true)&&
        !flight_world_landmark(true,1000,1,landmark,true)&&!flight_world_landmark(true,1000,6,landmark,false)&&
        !flight_world_landmark(true,1000,6,L"Field.Object.Interact.Type.MythicalBeast",true),
        "the fallback does not expose hidden offers, rumors, ground or interior markers");
    require(disclosed_flight_destination(2100,true,false)&&disclosed_flight_destination(2100,false,true),
        "either known or previously visited is native evidence for a live world entrance");
    require(!disclosed_flight_destination(2100,false,false)&&!disclosed_flight_destination(2100,{},false)&&
        !disclosed_flight_destination(2100,{},{})&&!disclosed_flight_destination(-1,true,true)&&
        !disclosed_flight_destination(1000,true,true),"an unknown or invalid exit cannot disclose a destination");
    // Shipped field minimap: ProjectionScale 0.03, RangeSize 220 by 220 (da-area-minimap.txt).
    require(marker_within_minimap_range(3600,.03,1.,220,220),"an entry 36 metres away at zoom 1 is inside the range rectangle");
    require(!marker_within_minimap_range(3700,.03,1.,220,220),"an entry past the inscribed range circle is not disclosed");
    require(!marker_within_minimap_range(3600,.03,2.,220,220),"zooming in shrinks the drawn range");
    require(marker_within_minimap_range(3600,.03,.5,220,220),"zooming out extends the drawn range");
    for(const auto bad:std::array<std::array<double,5>,5>{{{-1,.03,1,220,220},{100,0,1,220,220},{100,.03,0,220,220},
            {100,.03,1,0,220},{100,.03,1,220,-1}}})
        require(!marker_within_minimap_range(bad[0],bad[1],bad[2],bad[3],bad[4]),"non-positive or unreadable range inputs disclose nothing");
    require(std::string_view(marker_kind_label(L"Field.Object.Interact.Type.Shop.Vision"))=="Vision shop","the Vision shop icon has a verified kind label");
    require(std::string_view(marker_kind_label(L"Field.Object.Interact.Type.Shop.Inn"))=="Inn","the inn icon has a verified kind label");
    require(marker_kind_label(L"Field.Object.Interact.Type.Talk")&&!*marker_kind_label(L"Field.Object.Interact.Type.Talk"),
        "a talk marker is labelled from its actor");
    for(const auto tag:{L"Field.Object.Interact.Type.Treasure",L"Field.Object.Interact.Type.Transition",L"Field.Object.Interact.Type.Check",
            L"Field.Object.Interact.Type.Gimmick",L"None",L"",L"Shop.Vision"})
        require(!marker_kind_label(tag),"kinds the minimap does not draw by default have no label");
    const MarkerIdentity icon{false,-1,17,1,42},quest{true,2003,17,2,7};
    require(marker_identity_text(icon)=="marker:17:1:42"&&marker_identity_text(quest)=="side-quest:2003:17:2:7",
        "marker identities are stable per kind");
    require(marker_identity_object(marker_identity_text(icon))==17&&marker_identity_object(marker_identity_text(quest))==17,
        "the registry id is recoverable from both identity forms");
    for(const auto id:{"","marker:","marker:x:1:2","side-quest:2003","story:1","marker:12345678901:1:2","marker:-1:1:2"})
        require(!marker_identity_object(id),"malformed identities select nothing");
}
void filtered_quest_authority() {
    auto p=point();require(point_authorized(p),"a proven filtered-main-quest visible destination must remain usable");
    p.source=DestinationSource::RawScenario;
    require(!point_authorized(p),"raw ScenarioSection destination lists are unfiltered and must never authorize coordinates");
    p.source=DestinationSource::Unknown;require(!point_authorized(p),"unknown destination provenance must fail closed");
    p=point();p.key={0,0};p.field_object_id=12;
    require(point_authorized(p),"a registered main-quest marker may have no typed map-object key");
}
void journal_goal_maps() {
    const std::array<FilteredPoint,6> points{{
        {0,0,3060,true,{2,53}}, {0,0,3060,false,{}}, {1,0,2060,false,{}},
        {0,1,1000,false,{}}, {0,2,2061,false,{}}, {0,0,2010,false,{}}
    }};
    require(filtered_goal_maps(points)==std::vector<int>{2010,3060},
        "a tracked step selects only exact goal maps, once per map, excluding hints and region keys");
    auto bad=points;bad[0].object.id=-1;
    require(!filtered_goal_maps(bad),"a corrupt row must never authorize travel");
    require(filtered_goal_maps({})->empty(),"a text-only objective has no inferred coordinates");
    require(journal_object_goal(points,3060,{2,53})&&!journal_object_goal(points,3060,{1,53})&&
        !journal_object_goal(points,2060,{2,53})&&!journal_object_goal(bad,3060,{2,53}),
        "only the current step's exact map, object type and id identify the blueprints");
    for(const auto point:{FilteredPoint{0,0,2070,true,{1,39}},FilteredPoint{0,0,2080,true,{2,0}},
            FilteredPoint{0,0,1000,true,{1,13}},FilteredPoint{0,0,3080,true,{1,1}},
            FilteredPoint{0,0,2050,true,{1,0}},FilteredPoint{0,0,1000,true,{2,193}}}) {
        require(journal_object_goal(std::array{point},point.map_id,point.object),"support a specific Journal target, including key zero");
        auto other=point;other.role=1;
        require(!journal_object_goal(std::array{other},point.map_id,point.object),"a hint does not give a location");
        other=point;other.map_kind=1;
        require(!journal_object_goal(std::array{other},point.map_id,point.object),"a region does not identify a local placement");
        other=point;other.object_target=false;
        require(!journal_object_goal(std::array{other},point.map_id,point.object),"a map-only step cannot select a person");
    }
}
void filtered_point_epoch() {
    const std::array<FilteredPoint,3> points{{{0,0,7,true,{1,5}},{1,0,8,false,{0,0}},{0,0,7,true,{1,5}}}};
    const std::array<FilteredPoint,2> reordered{{points[1],points[0]}};
    const auto epoch=filtered_destination_epoch(std::span<const FilteredPoint>(points));
    require(!epoch.empty()&&epoch==filtered_destination_epoch(std::span<const FilteredPoint>(reordered)),
        "the filtered native point list must have a stable sorted and deduplicated epoch");
    auto changed=reordered;changed[0].role=0;
    require(epoch!=filtered_destination_epoch(std::span<const FilteredPoint>(changed)),"a role change with identical maps/keys must revoke the destination epoch");
    changed=reordered;changed[1].map_id=12;
    require(epoch!=filtered_destination_epoch(std::span<const FilteredPoint>(changed)),"a filtered destination map change must alter the epoch");
    require(filtered_destination_epoch({}).empty(),"an unreadable destination list must not retain an authorized epoch");
}
void point_authorization() {
    auto p=point();require(point_authorized(p),"a current disclosed local world point must be usable");
    for(int guard=0;guard<9;++guard) {
        p=point();
        if(guard==0)p.current_objective=false;
        if(guard==1)p.current_main=false;
        if(guard==2)p.disclosed=false;
        if(guard==3)p.same_world=false;
        if(guard==4)p.local=false;
        if(guard==5)p.coordinates=CoordinateSpace::Unknown;
        if(guard==6)p.coordinates=CoordinateSpace::Map2D;
        if(guard==7)p.key={0,0};
        if(guard==8)p.position.z=std::numeric_limits<double>::quiet_NaN();
        require(!point_authorized(p),"undisclosed, unrelated, cross-world, map2D or nonfinite evidence must not authorize a Vec3");
    }
    p=point();p.position.x=std::numeric_limits<double>::infinity();
    require(!point_authorized(p),"infinite world coordinates must fail");
}
void unique_point_selection() {
    auto p=point();
    std::array<PointEvidence,1> one{p};
    auto result=unique_disclosed_point(one);
    require(result&&result->x==10&&result->y==20&&result->z==30,"one positively authorized point must preserve its world coordinates");
    std::array<PointEvidence,2> ambiguous{p,p};ambiguous[1].position.x=50;
    require(!unique_disclosed_point(ambiguous),"multiple qualifying destinations are ambiguous, never nearest-target guesses");
    one[0].same_world=false;require(!unique_disclosed_point(one),"a foreign marker must not become a local point");
    one[0]=point();one[0].disclosed=false;require(!unique_disclosed_point(one),"an undisplayed marker must not authorize a destination");
    require(!unique_disclosed_point({}),"an empty marker list must not fabricate a point");
}
void objective_survives_destination_failure() {
    StorySnapshot known;
    known.world="world";known.player="player";known.objective_id="current-section";
    known.objective="The displayed current objective";known.ready=true;known.field_control=false;
    known.map_id=7;known.destination_epoch="earlier-authorized-points";
    StoryDestination point;point.id="current";point.label="Story destination";point.position=Vec3{1,2,3};
    point.disclosed=true;point.local=true;known.destinations.push_back(point);
    fail_story_capture(known);
    require(known.ready&&known.objective=="The displayed current objective"&&known.objective_id=="current-section"&&known.destination_epoch.empty(),
        "a destination failure must retain the positively captured current objective");
    require(known.world=="world"&&known.player=="player"&&!known.field_control&&known.destinations.empty()&&!known.unavailable_reason.empty(),
        "route failure must clear coordinates with feedback and keep passive speech gating independent");
    known.world.clear();known.destinations.push_back(point);
    fail_story_capture(known);
    require(!known.ready&&known.objective.empty()&&known.objective_id.empty()&&known.destinations.empty(),
        "a missing capture context must fail closed and never reuse earlier objective data");
}
struct WidgetNode {
    RenderFacts facts{true,true,true,4,1,1};
    WidgetNode* parent{};
    WidgetNode* tree_owner{};
    bool viewport{};
};
struct WidgetAccess {
    bool valid(WidgetNode* n)const{return n!=nullptr;}
    RenderFacts facts(WidgetNode* n)const{return n->facts;}
    std::optional<WidgetNode*> parent(WidgetNode* n)const{return n->parent;}
    std::optional<WidgetNode*> tree_owner(WidgetNode* n)const{return n->tree_owner;}
    std::optional<bool> in_viewport(WidgetNode* n)const{return n->viewport;}
};
void rendered_ancestor_chain() {
    WidgetNode root;root.viewport=true;
    WidgetNode minimap;minimap.tree_owner=&root;
    WidgetNode canvas;canvas.parent=&minimap;canvas.facts.user_widget=false;
    WidgetNode entry;entry.parent=&canvas;
    require(rendered_widget_chain(&entry,WidgetAccess{},&minimap),"an actual edge child with a rendered owning chain must be usable");
    root.facts.visibility=1;
    require(!rendered_widget_chain(&entry,WidgetAccess{},&minimap),"a collapsed HUD root must revoke a marker even when entry alpha is positive");
    root.facts.visibility=4;root.facts.opacity=0;
    require(!rendered_widget_chain(&entry,WidgetAccess{},&minimap),"transparent ancestors must revoke presentation");
    root.facts.opacity=1;entry.facts.alpha=0;
    require(!rendered_widget_chain(&entry,WidgetAccess{},&minimap),"a user widget with zero effective color alpha is not presented");
    entry.facts.alpha=1;entry.facts.owner_matches=false;
    require(!rendered_widget_chain(&entry,WidgetAccess{},&minimap),"foreign owning players must fail closed");
    entry.facts.owner_matches=true;entry.parent=&entry;
    require(!rendered_widget_chain(&entry,WidgetAccess{},&minimap),"widget cycles must be bounded and rejected");
    entry.parent=&canvas;root.viewport=false;
    require(!rendered_widget_chain(&entry,WidgetAccess{},&minimap),"a detached HUD chain must never be treated as rendered");
    root.viewport=true;WidgetNode foreign;
    require(!rendered_widget_chain(&entry,WidgetAccess{},&foreign),"the edge child must reach its verified minimap, not another rendered root");
}
// CDT_MapData_Prod GroupId rows for build 24250053 (2026-11-05 all-map catalog).
std::optional<std::vector<int>> cooked_group(int id) {
    static const std::vector<std::vector<int>> groups{{3000,3001},{2060,2061},
        {2010,2011,2012,2013,2014,2015,2016,2017,3020},{2110,2111,2112,2113,2114,3121,3140,3150,3160,5100},{3130,3131}};
    for(const auto& group:groups)if(std::find(group.begin(),group.end(),id)!=group.end())return group;
    if(id==2000||id==1000)return std::vector<int>{id};
    throw std::runtime_error("unexpected native group query");
}
void filtered_goal_areas() {
    std::array<FilteredPoint,3> points{{{0,0,7,false,{}},{1,0,99,false,{}},{0,0,7,false,{}}}};
    std::vector<int> calls;
    auto areas=goal_areas(points,[&](int id)->std::optional<std::vector<int>>{calls.push_back(id);return std::vector<int>{8,7,8};});
    require(areas&&areas->size()==1&&(*areas)[0].map==7&&(*areas)[0].maps==std::vector<int>({7,8})&&calls==std::vector<int>({7}),
        "query only unique current filtered Goal/Map IDs and retain exact plus native group IDs");
    areas=goal_areas(points,[](int)->std::optional<std::vector<int>>{return std::vector<int>{};});
    require(areas&&(*areas)[0].maps==std::vector<int>({7}),"the exact goal map stays in its area when the native row has no group");
    points[0].map_id=12;points[2].map_id=12;
    areas=goal_areas(points,[](int)->std::optional<std::vector<int>>{return std::vector<int>{13};});
    require(areas&&(*areas)[0].map==12&&(*areas)[0].maps==std::vector<int>({12,13}),"a changed destination epoch must not reuse earlier cached group maps");
    require(!goal_areas(points,[](int)->std::optional<std::vector<int>>{return {};}),"unavailable native group data must not fabricate equivalence");
    require(!goal_areas(points,[](int)->std::optional<std::vector<int>>{return std::vector<int>{-1};}),"invalid native map IDs must fail closed");
    require(!goal_areas(points,[](int)->std::optional<std::vector<int>>{return std::vector<int>(513,1);}),"oversized native groups must fail closed");
    areas=goal_areas(std::span<const FilteredPoint>{},[](int)->std::optional<std::vector<int>>{throw std::runtime_error("no query expected");});
    require(areas&&areas->empty(),"an empty filtered destination list must not query arbitrary groups");
    const std::array<FilteredPoint,2> two{{{0,0,3001,false,{}},{0,0,2000,true,{6,4}}}};
    areas=goal_areas(two,cooked_group);
    require(areas&&areas->size()==2&&(*areas)[0].map==2000&&(*areas)[0].maps==std::vector<int>({2000})&&
            (*areas)[1].map==3001&&(*areas)[1].maps==std::vector<int>({3000,3001}),"each filtered goal keeps its own native area");
}
void forward_only_story_exits() {
    // Earth Shrine: the filtered objective names entrance 3001; its native group adds interior 3000.
    const std::array<FilteredPoint,1> shrine{{{0,0,3001,false,{0,-1}}}};
    const auto shrine_areas=goal_areas(shrine,cooked_group);
    require(shrine_areas&&shrine_areas->size()==1,"the shrine fixture needs its native area");
    require(story_exit_advances(1000,3001,shrine,*shrine_areas),"an exit entering the destination area from outside advances");
    require(!story_exit_advances(3000,3001,shrine,*shrine_areas),
        "inside the destination area, the interior exit back to the entrance goal map does not advance");
    require(!story_exit_advances(3000,3000,shrine,*shrine_areas),
        "a same-map side passage never advances; its related map is the current map by native construction");
    require(!story_exit_advances(3001,1000,shrine,*shrine_areas),"an exit unrelated to the destination stays outside Story");
    const std::array<FilteredPoint,1> mitra{{{0,0,2000,false,{6,4}}}},rain{{{0,0,2000,true,{6,4}}}};
    require(!story_exit_advances(2000,2000,mitra,*goal_areas(mitra,cooked_group))&&!story_exit_advances(2000,2000,rain,*goal_areas(rain,cooked_group)),
        "town doors that stay in the destination map are not Story exits");
    // Dilmagia information NPCs are pointed targets in 2060.
    const std::array<FilteredPoint,3> dilmagia{{{0,0,2060,true,{1,12}},{0,0,2060,true,{1,15}},{0,0,2060,true,{1,17}}}};
    const auto dilmagia_areas=goal_areas(dilmagia,cooked_group);
    require(story_exit_advances(2061,2060,dilmagia,*dilmagia_areas),"a native-required return to the map holding pointed targets advances");
    require(!story_exit_advances(2060,2061,dilmagia,*dilmagia_areas),"leaving the map that holds the pointed targets does not advance");
    // Underground tunnel row: the pointed city waypoint (2110 Point 2) is behind a player already in goal map 3140.
    const std::array<FilteredPoint,2> tunnel_waypoint{{{0,0,3140,false,{0,-1}},{1,0,2110,true,{6,2}}}};
    const auto tunnel_waypoint_areas=goal_areas(tunnel_waypoint,cooked_group);
    require(!story_exit_advances(3140,2110,tunnel_waypoint,*tunnel_waypoint_areas),"a pointed waypoint in another map is not proven onward");
    const std::array<FilteredPoint,2> local_waypoint{{{0,0,2060,true,{1,12}},{1,0,2061,true,{2,9}}}};
    require(!story_exit_advances(2061,2060,local_waypoint,*goal_areas(local_waypoint,cooked_group)),
        "a pointed waypoint in the current map comes before exits toward a pointed goal");
    // Shipyard row: each map holds its own pointed target, so neither direction is offered.
    const std::array<FilteredPoint,3> shipyard{{{0,0,2060,true,{6,4}},{0,0,2061,false,{1,2}},{0,0,2061,true,{2,9}}}};
    const auto shipyard_areas=goal_areas(shipyard,cooked_group);
    require(!story_exit_advances(2060,2061,shipyard,*shipyard_areas)&&!story_exit_advances(2061,2060,shipyard,*shipyard_areas),
        "a pointed target in the current map takes priority, so two pointed maps cannot create a cycle");
    const std::array<FilteredPoint,1> king{{{0,0,3020,true,{6,0}}}};
    const auto king_areas=goal_areas(king,cooked_group);
    require(story_exit_advances(2010,3020,king,*king_areas),"the castle gate leads to the pointed goal's map");
    require(!story_exit_advances(3020,2010,king,*king_areas),"leaving the castle that holds the pointed goal does not advance");
    require(!story_exit_advances(2011,2012,king,*king_areas),"moving between other members of the goal's group is not proven forward");
    // Map-level goals give no native direction between exits inside their area.
    const std::array<FilteredPoint,1> tunnel{{{0,0,3140,false,{0,-1}}}};
    const auto tunnel_areas=goal_areas(tunnel,cooked_group);
    require(!story_exit_advances(3140,2110,tunnel,*tunnel_areas)&&!story_exit_advances(3140,3150,tunnel,*tunnel_areas),
        "an unaudited map-level goal map cannot choose among its group's exits");
    const std::array<FilteredPoint,2> factory{{{0,0,3130,false,{0,-1}},{0,0,3131,false,{0,-1}}}};
    const auto factory_areas=goal_areas(factory,cooked_group);
    require(!story_exit_advances(3130,3131,factory,*factory_areas)&&!story_exit_advances(3131,3130,factory,*factory_areas),
        "two map-level goals in one group cannot create a two-way Story cycle");
    require(!story_exit_advances(1000,3001,shrine,{}),"without verified native group areas no related exit is proven forward");
    require(!story_exit_advances(-1,3001,shrine,*shrine_areas)&&!story_exit_advances(1000,-1,shrine,*shrine_areas),"unknown maps fail closed");
}
void audited_forward_story_exits() {
    const std::array<FilteredPoint,1> shrine{{{0,0,3001,false,{0,-1}}}};
    const auto areas=goal_areas(shrine,cooked_group);
    require(areas&&story_exit_advances(3001,3000,shrine,*areas),
        "the shrine entrance keeps its exit into the interior holding C01_008_01_B and C01_008_02");
    const std::array<FilteredPoint,1> capital{{{0,0,2010,false,{3,12}}}};
    const auto capital_areas=goal_areas(capital,cooked_group);
    require(story_exit_advances(2010,3020,capital,*capital_areas),"the burning capital keeps its audited castle gate");
    require(!story_exit_advances(2010,2011,capital,*capital_areas)&&!story_exit_advances(3020,2010,capital,*capital_areas),
        "an audited goal map authorizes only its audited direction");
    const std::array<FilteredPoint,2> extra{{shrine[0],{0,0,2000,false,{0,-1}}}};
    require(!story_exit_advances(3001,3000,extra,*goal_areas(extra,cooked_group)),"a different filtered destination list cannot borrow the audit");
    auto pointed=shrine;pointed[0].object_target=true;pointed[0].object={2,8};
    require(!story_exit_advances(3001,3000,pointed,*goal_areas(pointed,cooked_group)),"a pointed objective uses its own target rather than the audit");
    const std::array<FilteredPoint,1> interior{{{0,0,3000,false,{0,-1}}}};
    require(!story_exit_advances(3001,3000,interior,*goal_areas(interior,cooked_group)),"the audit is specific to the entrance destination");
}
void destination_area_feedback() {
    const std::array<FilteredPoint,1> shrine{{{0,0,3001,false,{0,-1}}}};
    const auto areas=goal_areas(shrine,cooked_group);
    require(areas&&destination_area_reached(3000,shrine,*areas)&&destination_area_reached(3001,shrine,*areas),
        "both shrine maps are inside the objective's destination area");
    require(!destination_area_reached(1000,shrine,*areas)&&!destination_area_reached(2014,shrine,*areas),
        "the world map and the opening castle remain outside it, keeping cross-area feedback and the castle route");
    const std::array<FilteredPoint,1> rain{{{0,0,2000,true,{6,4}}}};
    require(!destination_area_reached(2000,rain,*goal_areas(rain,cooked_group)),"a pointed target in this map is not an unmarked destination area");
    const std::array<FilteredPoint,3> dilmagia{{{0,0,2060,true,{1,12}},{0,0,2060,true,{1,15}},{0,0,2060,true,{1,17}}}};
    require(!destination_area_reached(2061,dilmagia,*goal_areas(dilmagia,cooked_group)),"a pointed target elsewhere still needs an onward exit");
    const std::array<FilteredPoint,2> split{{shrine[0],{0,0,2000,false,{0,-1}}}};
    require(!destination_area_reached(3000,split,*goal_areas(split,cooked_group)),"another goal outside this area keeps cross-area feedback");
    require(!destination_area_reached(3000,shrine,{})&&!destination_area_reached(-1,shrine,*areas),"unverified areas or maps fail closed");
    const auto reason=destination_area_reason("Earth Shrine");
    require(reason.find("Earth Shrine")!=std::string::npos&&reason.find("another area")==std::string::npos,
        "in-area feedback names the native destination without claiming it is elsewhere");
    require(!destination_area_reason("").empty()&&destination_area_reason("").find(", .")==std::string::npos,"an untitled destination area still explains itself");
}
void registry_marker_identity() {
    const std::array<int,2> distinct{0,1},duplicates{7,7},invalid{-1,7};
    require(unique_capture_ids(distinct,1024),"distinct registered IDs remain distinct even when their typed object keys are both None/default");
    require(!unique_capture_ids(duplicates,1024),"duplicate actual widget or VM IDs cannot identify one presented actor safely");
    require(!unique_capture_ids(invalid,1024),"negative registry IDs must fail closed");
    require(!unique_capture_ids(distinct,1),"oversized native capture lists must remain bounded");
}
void native_parameter_extent_and_allocation() {
    for(const auto layout:std::array<std::array<int,3>,4>{{{168,160,1},{104,96,1},{232,224,1},{64,56,1}}}) {
        const auto valid=[&](int parms,int properties,int offset){return native_call_layout(parms,properties,offset,layout[0],layout[1],layout[2],512);};
        require(valid(layout[1]+layout[2],layout[0],layout[1])==NativeLayoutResult::Valid,
            "the exact logical parameter end is valid independently of the audited reflected allocation");
        require(valid(layout[0],layout[0],layout[1])==NativeLayoutResult::Valid,"the audited padded parameter representation remains valid");
        for(int parms=layout[1]+layout[2]+1;parms<layout[0];++parms)
            require(valid(parms,layout[0],layout[1])==NativeLayoutResult::WrongParameterExtent,"unexpected intermediate sizes must not be accepted");
        require(valid(layout[1],layout[0],layout[1])==NativeLayoutResult::WrongParameterExtent&&
                valid(layout[0]+1,layout[0],layout[1])==NativeLayoutResult::WrongParameterExtent,
            "underlength or oversized parameter extents remain invalid");
        require(valid(layout[0],layout[0]+1,layout[1])==NativeLayoutResult::WrongAllocation,
            "the exact allocation size is still mandatory");
        require(valid(layout[0],layout[0],layout[1]+1)==NativeLayoutResult::WrongReturnOffset,
            "the return offset is still exact");
    }
    require(native_call_layout(8,8,0,8,0,8,512)==NativeLayoutResult::Valid,"unambiguous unpadded native getters remain valid");
    for(const auto bad:std::array<std::array<int,3>,5>{{{0,0,1},{513,0,1},{168,-1,1},{168,160,0},{168,160,9}}})
        require(native_call_layout(bad[0],bad[0],bad[1],bad[0],bad[1],bad[2],512)==NativeLayoutResult::InvalidBounds,
            "zero/oversized allocations, negative offsets and out-of-bounds returns remain rejected");
}
void distinct_call_problem_logging() {
    NativeProblemDeduplicator reported;
    require(reported.accept("layout parms=161 allocation=168"),"the first concrete layout problem must be reportable");
    require(!reported.accept("layout parms=161 allocation=168"),"repeating an 80ms capture must not spam the same problem");
    require(reported.accept("return property")&&!reported.accept("layout parms=161 allocation=168"),
        "alternating failures must not re-log earlier distinct problems");
    for(int i=0;i<14;++i)require(reported.accept("other "+std::to_string(i)),"the bounded diagnostic set should retain distinct problems");
    require(!reported.accept("over capacity")&&!reported.accept(std::string(513,'x')),
        "diagnostic memory and log volume remain bounded");
}
struct Value {
    virtual ~Value()=default;
    virtual int tag()const{return 73;}
    std::string text;
    std::vector<int> values;
};
struct Property {
    int initialized{},destroyed{};
    bool throws{};
    std::string* order{};
    char name{'A'};
    void InitializeValue(void* value) {
        ++initialized;if(throws)throw std::runtime_error("initializer failure");
        new(value) Value;if(order)*order+=name;
    }
    void DestroyValue(void* value) {
        ++destroyed;static_cast<Value*>(value)->~Value();if(order)*order+=static_cast<char>(name-'A'+'a');
    }
};
using Storage=std::array<std::byte,sizeof(Value)>;
static_assert(!std::is_copy_constructible_v<ScopedNativeValue<Property>>);
void nontrivial_lifetime() {
    Property property;alignas(Value) Storage storage;
    {
        ScopedNativeValue owned(property,storage.data());
        require(property.initialized==1,"native values must be initialized before reading any nontrivial field");
        auto* value=reinterpret_cast<Value*>(storage.data());
        require(value->tag()==73&&value->text.empty()&&value->values.empty(),"the initializer must construct vptr, text and array state");
        value->text="localized objective";value->values={1,2,3};
        require(property.destroyed==0,"the native output must remain alive while snapshot values are copied");
    }
    require(property.destroyed==1,"each constructed native output must be destroyed exactly once");
}
void exception_cleanup() {
    Property outer,failed;failed.throws=true;alignas(Value) Storage a,b;
    bool caught=false;
    try {
        ScopedNativeValue first(outer,a.data());
        ScopedNativeValue second(failed,b.data());
    } catch(const std::runtime_error&) {caught=true;}
    require(caught&&outer.initialized==1&&outer.destroyed==1,"later initialization failure must unwind earlier constructed native values");
    require(failed.initialized==1&&failed.destroyed==0,"a failed initializer must not destroy an unconstructed value");
}
void reverse_cleanup_order() {
    std::string order;Property a,b;a.order=&order;b.order=&order;b.name='B';
    alignas(Value) Storage x,y;
    {
        ScopedNativeValue first(a,x.data());ScopedNativeValue second(b,y.data());
        require(order=="AB","native output parameters must be initialized before use");
    }
    require(order=="ABba","native output parameters must be destroyed in reverse ownership order");
}
void burning_castle_uses_the_current_floor_and_rescue_objective() {
    using resonance::story_input_detail::BurningCastleLeg;
    using resonance::story_input_detail::burning_castle_leg;
    require(burning_castle_leg(3020,1001,1110,1,{-40000,0,2.15})==BurningCastleLeg::Hall,
        "the rescue starts at the entrance hall doors");
    require(burning_castle_leg(3020,1001,1110,2,{-31797,0,22.15})==BurningCastleLeg::UpperLadder,
        "the burning lower hall leads around the blocked main stairs to the upper ladder");
    require(burning_castle_leg(3020,1001,1110,3,{-27700,6550,1320})==BurningCastleLeg::EastWing,
        "the top of the ladder leads onward into the east wing");
    require(burning_castle_leg(3020,1001,1110,5,{-10925,5800,1182.15})==BurningCastleLeg::KingChamber,
        "the east wing leads to the king's chamber");
    require(burning_castle_leg(3020,1001,1110,4,{-13316.606,6743.749,502.15})==BurningCastleLeg::KingChamber&&
        burning_castle_leg(3020,1001,1110,4,{-13704.616,343.248,645.707})==BurningCastleLeg::KingChamber,
        "the lower treasure room and return stair use the east wing route to the king");
    require(burning_castle_leg(3020,1001,1110,-1,{-13389.57,-337.14,826.39})==BurningCastleLeg::KingChamber,
        "the king's chamber stays selected through the east stair's area boundary");
    require(!burning_castle_leg(3020,1001,1110,4,{-13316.606,6743.749,140.}),
        "geometry below the east treasure floor is outside the walking leg");
    require(!burning_castle_leg(3020,1001,1120,2,{-31797,0,22.15})&&
        !burning_castle_leg(2014,1001,1110,2,{-31797,0,22.15})&&
        !burning_castle_leg(3020,1002,1110,2,{-31797,0,22.15}),
        "the rescue route cannot leak into other castle visits or objectives");
}
void kol_uses_the_current_objective_and_room() {
    using Kind=KolStoryLeg::Kind;
    constexpr std::array inn{FilteredPoint{0,0,2020,false,{}},FilteredPoint{0,0,2020,true,{1,10}}};
    constexpr std::array rental{FilteredPoint{0,0,2020,true,{1,11}}};
    const auto approach=kol_story_leg(1140,0,inn);
    const auto keeper=kol_story_leg(1140,3,inn);
    const auto exit=kol_story_leg(1150,3,rental);
    const auto stablehand=kol_story_leg(1150,0,rental);
    require(approach&&approach->kind==Kind::InnApproach&&keeper&&keeper->kind==Kind::Innkeeper&&
        keeper->contact==&inn[1],"the innkeeper replaces the village marker after entering the inn");
    require(exit&&exit->kind==Kind::InnExit&&stablehand&&stablehand->kind==Kind::Stablehand&&
        stablehand->contact==&rental[0],"the rental objective leads out of the inn and then to the stablehand");
    constexpr std::array path_points{FilteredPoint{1,0,2020,true,{1,11}},FilteredPoint{0,1,2020,true,{1,11}},
        FilteredPoint{0,0,2040,true,{1,11}}};
    require(!kol_story_leg(1140,3,std::span{inn}.first(1))&&!kol_story_leg(1150,0,path_points)&&
        !kol_story_leg(1150,0,inn)&&!kol_story_leg(1150,2,rental)&&!kol_story_leg(1160,0,rental),
        "Kol steps require the current native goal in a matching room and phase");
    const auto south_house=kol_story_leg(1150,2,rental,Vec3{-2920.84,25603.10,102.15});
    const auto west_house=kol_story_leg(1140,1,inn,Vec3{-2939.52,31254.30,102.15});
    require(south_house&&south_house->kind==Kind::HouseExit&&south_house->exit_id==1&&south_house->exit_point==22&&
        west_house&&west_house->kind==Kind::HouseExit&&west_house->exit_id==2&&west_house->exit_point==20,
        "both native house arrivals lead through their own return door before continuing Story");
    require(!kol_story_leg(1150,2,rental,Vec3{8700,6000,102.15})&&
        !kol_story_leg(1150,2,path_points,Vec3{-2920.84,25603.10,102.15}),
        "the house route requires the matching location and a visible Kol objective");
}
void maw_barriers_in_trail_order() {
    using K=PickupStep::Kind;
    const Vec3 spawn{3483,-16050,-398},save{3221,-14657,-698},lower{3400,-12016,-1198};
    const Vec3 first{200,-14150,76},second{-250,-8947,573},shard{-1827,-5745,11};
    const Vec3 exit{1388,5700,1315},monster{-2502,-5555,100};
    const auto both=[](int){return true;};
    const auto upper=[](int i){return i==1;};
    const auto cleared=[](int){return false;};
    for(auto from:{spawn,save}) {
        for(auto goal:{first,second,shard,monster,exit}) {
            const auto step=pickups::maw_step(from,goal,both);
            require(step.kind==K::Monster&&step.id==0&&step.map==3010,"the first active barrier on the way out of the entrance");
            require(pickups::maw_step(from,goal,cleared).kind==K::Direct,"cleared encounters never block the path");
        }
        for(auto goal:{first,second})require(pickups::maw_step(from,goal,upper).kind==K::Direct,
            "both chests on the middle trail are reachable after the first battle");
    }
    for(auto from:{lower,first,second})for(auto goal:{shard,exit,Vec3{-1256,-2166,418}}) {
        const auto step=pickups::maw_step(from,goal,upper);
        require(step.kind==K::Monster&&step.id==1,"first chest spur joins the upper approach without backtracking");
    }
    require(pickups::maw_step(spawn,save,both).kind==K::Direct&&
            pickups::maw_step(first,second,both).kind==K::Direct&&
            pickups::maw_step(shard,exit,both).kind==K::Direct,"same-section targets stay direct");
}
void maw_trail_branches() {
    using enum maw_trail::Stop;
    using maw_trail::turns;
    const Vec3 spawn{3483,-16050,-398},save{3221,-14657,-698};
    for(const auto stop:{Chest6,Chest2,Chest1,Chest5,Chest12,Chest10,Chest0,Shard,UpperSave,Island}) {
        const auto lane=turns(spawn,stop);
        const auto via_save=turns(save,stop);
        require(!lane.empty()&&!via_save.empty()&&via_save.back().x==lane.back().x,"both starts reach each cave branch");
        const auto back=turns(lane.back(),Entrance);
        require(!back.empty()&&back.back().y<-17000.,"turn back to the cave exit from each branch");
        bool lower=false,upper=false;
        for(auto p:lane) {
            lower|=p.x>4000.&&p.y>=-12650.;
            upper|=p.y>=-5895.;
        }
        require(lower&&upper==(stop!=Chest6&&stop!=Chest2),"each branch uses only the necessary crossings");
    }
    require(turns({10000,10000,2000},Island).empty(),"do not start a surveyed walk outside the cave trail");
}
void forest_path_branches() {
    using enum forest_path::Stop;
    using forest_path::turns;
    const auto south=turns({-2356,-36691,2},SouthChest);
    const auto north=turns({-5597,43164,102},NorthChest);
    const auto save=turns({-5853,43164,102},NorthSave);
    require(!south.empty()&&south.back().x==235&&south.back().y==-32000,"south chest by the west branch");
    require(!north.empty()&&north.back().x==1004&&north.back().y==37387,"north chest via the east fork");
    require(!save.empty()&&save.back().y==41204&&save.size()<north.size(),"stop at the save point before the fork");
    require(turns(south.back(),NorthChest).empty()&&turns(north.back(),SouthChest).empty(),
        "never walk between disconnected sections");
    require(pickups::between(3271,south.back(),north.back()).id==0&&
            pickups::between(3271,north.back(),south.back()).id==3,"the first step to a distant chest is the local passage");
    for(auto dest:{ToNorth,Entrance,SouthSave,SouthShard})require(!turns(south.back(),dest).empty(),"south chest return");
    for(auto dest:{ToSouth,NorthExit,NorthSave,NorthShard})require(!turns(north.back(),dest).empty(),"north chest return");
}
void shield_clues_from_both_wings() {
    using enum shield::Clue;
    const Vec3 guard{-11473.74,-3004.71,1182.15},soldier{-13522.79,-6909.47,402.15},note{-11033.,6275.,1182.};
    const auto check=[](Vec3 position,shield::Clue from,shield::Clue to,Vec3 destination) {
        require(shield::wing(position)==from,"wrong floor or castle wing after clue");
        const auto turns=shield::castle(position,to);
        require(!turns.empty()&&turns.back().x==destination.x&&turns.back().y==destination.y&&
            turns.back().z==destination.z,"must finish on the selected side of the castle");
        const auto door=from==Guard?-12280.:-13080.;
        bool outside=from==Soldier;
        for(const auto& turn:turns) {
            if(turn.x==door)outside=true;
            if(turn.z<1150.)require(outside,"route dropped through floor before reaching the door");
        }
        require(outside,"route must leave through the inner door trigger");
    };
    for(auto p:{guard,Vec3{-12018.,-2525.27,1182.},Vec3{-11828.,-2525.21,1182.}}) {
        check(p,Guard,Soldier,shield::lower_stairs.back());
        check(p,Guard,Note,shield::note_stairs.back());
    }
    check(soldier,Soldier,Guard,shield::guard_stairs.back());
    check(soldier,Soldier,Note,shield::note_stairs.back());
    check(note,Note,Guard,shield::guard_stairs.back());
    check(note,Note,Soldier,shield::lower_stairs.back());
    require(!shield::indoors({-12478.,-3200.,1182.},Guard)&&!shield::indoors({-13280.,5600.,1182.},Note),
        "do not turn back through a door after leaving its room");
}
void shield_ruins_banks_and_floors() {
    using enum shield::Ruins;
    using shield::ruins;
    const Vec3 entry{0,0,102},passage{5300.,8700.,-297.6},bank{5318.71,10193.71,-297.85};
    require(ruins(0,entry,false,false)==Outer&&ruins(0,entry,true,true)==Outer&&
        ruins(0,entry,true,false)==Teleport,"only a collapsed, unrepaired bridge needs a detour");
    for(auto p:{passage,bank}) {
        require(ruins(1,p,false,false)==None&&ruins(1,p,true,true)==None&&
            ruins(1,p,true,false)==BridgeReturn&&ruins(6,p,true,false)==BridgeReturn&&
            ruins(1,p,true,{})==None&&ruins(1,p,{},false)==None,"check both bridge flags on the near bank");
    }
    require(ruins(0,{7760,-245,-1498},true,false)==Lower&&ruins(1,{11400,12400,-298},true,false)==None&&
        ruins(1,{4800,11160,-298},true,false)==None,"do not loop at the lower save point or far bank");
    require(ruins(7,{5200,850,-1098},true,true)==SideRoom&&ruins(2,{7800,17800,102},true,true)==Inner&&
        ruins(-1,entry,true,false)==None,"keep the side rooms distinct from the entrance");
}
void kolobos_story_follows_the_current_room_and_bridge_state() {
    using Leg=KolobosStoryLeg;
    constexpr std::array goal{FilteredPoint{0,0,3040,false,{}}};
    const auto leg=[&](int area,Vec3 player,std::optional<bool> bridge_event=false) {
        return kolobos_story_leg(3040,1001,1190,area,player,goal,bridge_event);
    };
    require(leg(0,{1736,0,102.15})==Leg::BridgePassage&&
        leg(0,{7800,300,-1497.85},true)==Leg::DeeperPassage,
        "the entrance and lower hall share an area ID but lead to different passages");
    require(leg(1,{5300,8700,-297.6})==Leg::Bridge&&
        leg(3,{5400,24000,102.15},true)==Leg::Ladder&&
        leg(1,{6390.642,10696.266,-697.924},true)==Leg::LowerPassage,
        "follow the live bridge event, then the ladder and the passage from its landing");
    require(leg(7,{5200,850,-1200})==Leg::SideRoomReturn&&
        leg(1,{7600,9250,-297.85})==Leg::Bridge&&
        leg(5,{7600,-1700,300})==Leg::BridgePassage&&
        leg(6,{7600,8940,-297.85})==Leg::Bridge&&
        leg(4,{7100,29950,0},true)==Leg::InnerRoomReturn&&
        leg(2,{7450,28000,0},true)==Leg::InnerPassage,
        "a detour uses the exit on the current side of the ruins");
    constexpr std::array markers{FilteredPoint{1,0,3040,false,{}},FilteredPoint{0,1,3040,false,{}}};
    require(!kolobos_story_leg(3040,1001,1190,0,{1736,0,102.15},markers,false)&&
        !kolobos_story_leg(3040,1001,1205,0,{1736,0,102.15},goal,false)&&
        !kolobos_story_leg(3040,1002,1190,0,{1736,0,102.15},goal,false)&&
        !kolobos_story_leg(2020,1001,1190,0,{1736,0,102.15},goal,false)&&
        !leg(0,{1736,0,-700})&&!leg(1,{5300,8700,-297.6},std::nullopt),
        "the route requires the current native goal and a known room, floor and bridge state");
}
void kolobos_handoff_uses_the_next_displayed_goal() {
    constexpr std::array goal{FilteredPoint{0,0,2030,true,{1,1}}};
    constexpr std::array waypoint{FilteredPoint{1,0,2030,true,{1,1}}};
    require(grandport_from_felicitas(2040,1001,1205,goal)&&
        !grandport_from_felicitas(2040,1001,1200,goal)&&
        !grandport_from_felicitas(3040,1001,1205,goal)&&
        !grandport_from_felicitas(2040,1001,1205,waypoint),
        "the exit from Felicitas requires the current Grandport objective after the ruins");
    constexpr std::array ruins_goal{FilteredPoint{0,0,3040,true,{1,1}}};
    constexpr std::array ruins_waypoint{FilteredPoint{1,0,3040,true,{1,1}}};
    require(kolobos_from_felicitas(2040,1001,ruins_goal)&&
        !kolobos_from_felicitas(3040,1001,ruins_goal)&&
        !kolobos_from_felicitas(2040,1002,ruins_goal)&&
        !kolobos_from_felicitas(2040,1001,ruins_waypoint)&&
        !kolobos_from_felicitas(2040,1001,goal),
        "Kolobos Ruins needs the Felicitas exit only for the active main objective");
}
void thunderclap_crossing_uses_the_current_mountain_objective() {
    constexpr std::array mountain{FilteredPoint{0,0,3050,false,{}}};
    constexpr std::array other{FilteredPoint{0,0,2050,false,{}}};
    constexpr std::array local_object{FilteredPoint{0,0,3050,true,{2,4}}};
    require(thunderclap_crossing(3050,1002,2040,mountain)&&thunderclap_crossing(1000,1002,2040,mountain),
        "the crossing uses the local passage and the main world-map entrance for the current objective");
    require(!thunderclap_crossing(3050,1002,2050,mountain)&&!thunderclap_crossing(3050,1002,2040,other)&&
        !thunderclap_crossing(3050,1002,2040,local_object)&&!thunderclap_crossing(2031,1002,2040,mountain),
        "the authored far-side passage applies only to the active map-level crossing objective");
}
void siren_story_follows_the_door_ascent_and_return() {
    using Leg=SirenStoryLeg;
    constexpr std::array tower{FilteredPoint{0,0,3030,false,{}}};
    constexpr std::array harbor{FilteredPoint{0,0,2030,true,{1,1}}};
    constexpr std::array waypoint{FilteredPoint{1,0,3030,false,{}}};
    require(siren_story_leg(3030,1001,1220,0,{-6500,0,102},tower,false)==Leg::EntranceDoor&&
        siren_story_leg(3030,1001,1230,0,{-5640,0,99.65},tower,false)==Leg::EntranceDoor&&
        siren_story_leg(3030,1001,1230,0,{-5640,0,99.65},tower,true)==Leg::Ascent,
        "the door interaction gives way to the ascent when the native entrance opens");
    require(siren_story_leg(3030,1001,1230,2,{-2500,-300,3500},tower,{})==Leg::Ascent&&
        siren_story_leg(3030,1001,1230,5,{11536,0,7095},tower,{})==Leg::Ascent,
        "the summit passage stays the live objective from the lower and upper walkways");
    require(siren_story_leg(3030,1001,1240,6,{9060,0,17900},harbor,{})==Leg::SummitReturn&&
        siren_story_leg(3030,1001,1240,5,{12689,752,6956},harbor,{})==Leg::ReturnSavePoint&&
        siren_story_leg(3030,1001,1240,0,{-6002,-312,90},harbor,{})==Leg::WorldExit,
        "the Grandport objective follows the native return point, teleport and entrance exit");
    require(!siren_story_leg(3030,1001,1230,0,{-5640,0,99.65},waypoint,true)&&
        !siren_story_leg(3030,1001,1240,6,{9060,0,17900},tower,{})&&
        !siren_story_leg(3080,1003,1230,0,{-5640,0,99.65},tower,true),
        "Siren steps require a matching current quest, map and filtered goal");
}
}
int main() {
    using namespace quest_approach;
    require(active_moogle(500,"SubEv_C05_MogChase_05_NPC01")&&active_moogle(501,"SubEv_C05_MogChase_05_NPC02")&&
            active_moogle(502,"SubEv_C05_MogChase_05_NPC03"),"all three live chase prompts");
    for(int id=500;id<=508;++id) {
        const int number=1+(id-500)%3;
        require(mog_number(id)==number&&mog_quest(id)==34+(id-500)/3&&
            active_moogle(id,"SubEv_C05_MogChase_05_NPC0"+std::to_string(number))&&
            !active_moogle(id,"")&&!active_moogle(id,"SubEv_C05_MogChase_09_library"),
            "each round reuses only its own three active NPC events");
        const auto spot=mog_crossing(id);
        require(spot.has_value()==(id>=503)&&(!spot||spot->area==((id==503||id==508)?0:3)),
            "the first chase follows moving prompts, later crossings keep the correct terrace");
    }
    require(at_mog_crossing({0.,45.,42.},{})&&!at_mog_crossing({0.,46.,0.},{})&&
        !at_mog_crossing({0.,0.,100.},{}),"wait at the crossing using foot height, never the actor centre");
    require(duggle_chest(1,{500.,1500.,61.34})==1&&duggle_chest(2,{900.,-1400.,61.34})==2&&
        !duggle_chest(1,{900.,-1400.,61.34})&&!duggle_chest(2,{900.,-1400.,450.})&&
        !duggle_chest(3,{2099.,1408.,18.}),"match Duggle chests by placement and keep the shard separate");
    require(!mog_quest(499)&&!mog_quest(509)&&!mog_crossing(509)&&
            !active_moogle(509,"SubEv_C05_MogChase_05_NPC01"),"no targets outside the three rounds");
    require(!active_moogle(501,"")&&!active_moogle(502,"SubEv_C05_MogChase_05_NPC01")&&
            !active_moogle(503,"SubEv_C05_MogChase_05_NPC03")&&!active_moogle(31,"")&&
            !active_moogle(500,"SubEv_C05_MogChase_09_library"),"exclude caught, mismatched and out-of-play moogles");
    const auto bridge=mog_bridge(500,{15554.,4513.,120.});
    const auto ramp=mog_bridge(500,{16100.,4200.,206.});
    require(bridge&&bridge->x==15554.&&bridge->y==4200.&&bridge->z==42.15&&
            ramp&&std::abs(ramp->z-106.18)<1.&&!mog_bridge(501,{15554.,4513.,120.})&&
            !mog_bridge(500,{16100.,-4200.,206.}),"live bridge and slope are limited to the first chase circuit");
    require(mog_bridge(500,{15445.,3569.,115.})&&mog_bridge(500,{15680.,3525.,229.})&&
            mog_bridge(500,{15909.,4722.,145.},-160.)&&!mog_bridge(500,{15680.,3350.,229.}),
        "both outer arcs of the live moogle circuit stay in range of the bridge");
    require(waterfall(0,false)==12&&waterfall(3,false)==1&&waterfall(6,false)==local,"Amelia's passage chain");
    require(waterfall(1,false)==climb&&waterfall(2,false)==climb,"Amelia's ladder");
    require(waterfall(6,true)==14&&waterfall(3,true)==descend&&waterfall(1,true)==13&&waterfall(0,true)==11,"return from Amelia");
    require(waterfall(99,false)==local,"unknown floor");
    require(factory_warp({10501,1282,402})==7&&factory_warp({16493,4758,272})==8&&
            factory_warp({16619,-4900,782})==13,"closest lower terrace teleport");

    int failures=0;
    const std::array<std::pair<const char*,void(*)()>,62> tests{{
        {"journal_goal_maps",journal_goal_maps},
        {"siren_story_follows_the_door_ascent_and_return",siren_story_follows_the_door_ascent_and_return},
        {"thunderclap_crossing_uses_the_current_mountain_objective",thunderclap_crossing_uses_the_current_mountain_objective},
        {"maw_barriers_in_trail_order",maw_barriers_in_trail_order},
        {"maw_trail_branches",maw_trail_branches},
        {"forest_path_branches",forest_path_branches},
        {"shield_clues_from_both_wings",shield_clues_from_both_wings},
        {"shield_ruins_banks_and_floors",shield_ruins_banks_and_floors},
        {"kolobos_story_follows_the_current_room_and_bridge_state",kolobos_story_follows_the_current_room_and_bridge_state},
        {"kolobos_handoff_uses_the_next_displayed_goal",kolobos_handoff_uses_the_next_displayed_goal},
        {"kol_uses_the_current_objective_and_room",kol_uses_the_current_objective_and_room},
        {"burning_castle_uses_the_current_floor_and_rescue_objective",burning_castle_uses_the_current_floor_and_rescue_objective},
        {"shard_routes_follow_current_landings_and_visits",shard_routes_follow_current_landings_and_visits},
        {"field_links_follow_reachable_landings_in_both_directions",field_links_follow_reachable_landings_in_both_directions},
        {"pickup_routes_use_the_current_floor_and_live_next_stop",pickup_routes_use_the_current_floor_and_live_next_stop},
        {"library_story_routes_from_the_current_floor_to_an_unfinished_tome",library_story_routes_from_the_current_floor_to_an_unfinished_tome},
        {"mysidia_story_requires_the_current_phase_and_goal",mysidia_story_requires_the_current_phase_and_goal},
        {"ultima_story_uses_unlocked_clear_save_and_current_movement",ultima_story_uses_unlocked_clear_save_and_current_movement},
        {"research_lab_requires_current_clearance_and_room",research_lab_requires_current_clearance_and_room},
        {"research_lab_follows_native_puzzle_changes",research_lab_follows_native_puzzle_changes},
        {"research_lab_routes_each_portal_landing_and_elevator",research_lab_routes_each_portal_landing_and_elevator},
        {"train_escape_selects_the_current_forward_door",train_escape_selects_the_current_forward_door},
        {"dungeon_story_routes_to_the_current_side_of_the_key_gate",dungeon_story_routes_to_the_current_side_of_the_key_gate},
        {"factory_story_follows_the_native_conveyor_landings",factory_story_follows_the_native_conveyor_landings},
        {"factory_rotation_guidance_uses_the_current_deck_angle",factory_rotation_guidance_uses_the_current_deck_angle},
        {"captain_story_stays_forward_along_the_hall",captain_story_stays_forward_along_the_hall},
        {"forge_story_changes_after_the_lift_ride",forge_story_changes_after_the_lift_ride},
        {"wind_shrine_landing_steps",wind_shrine_landing_steps},
        {"mobliz_escape_steps",mobliz_escape_steps},
        {"cave_story_tracks_the_current_bank",cave_story_tracks_the_current_bank},
        {"olderion_return_routes_follow_the_current_side",olderion_return_routes_follow_the_current_side},
        {"water_shrine_routes_follow_water_and_landings",water_shrine_routes_follow_water_and_landings},
        {"shrine_bridges_require_current_water_and_aligned_support",shrine_bridges_require_current_water_and_aligned_support},
        {"opening_section_continuation",opening_section_continuation},
        {"opening_continuations_from_entry",opening_continuations_from_entry},
        {"opening_overlap_rules",opening_overlap_rules},
        {"partial_candidate_read_failure",partial_candidate_read_failure},
        {"unreadable_duplicate_stays_ambiguous",unreadable_duplicate_stays_ambiguous},
        {"linked_story_exit_uses_one_route",linked_story_exit_uses_one_route},
        {"opening_menu_capture_keeps_epoch",opening_menu_capture_keeps_epoch},
        {"native_array_bounds",native_array_bounds},{"active_key_validation",active_key_validation},
        {"current_world_scope",current_world_scope},{"destination_identity_changes",destination_identity_changes},
        {"filtered_quest_authority",filtered_quest_authority},{"filtered_point_epoch",filtered_point_epoch},
        {"enterprise_radar_searches",enterprise_radar_searches},
        {"minimap_marker_gates",minimap_marker_gates},
        {"point_authorization",point_authorization},{"unique_point_selection",unique_point_selection},
        {"objective_survives_destination_failure",objective_survives_destination_failure},
        {"rendered_ancestor_chain",rendered_ancestor_chain},{"filtered_goal_areas",filtered_goal_areas},
        {"forward_only_story_exits",forward_only_story_exits},{"audited_forward_story_exits",audited_forward_story_exits},
        {"destination_area_feedback",destination_area_feedback},
        {"registry_marker_identity",registry_marker_identity},
        {"native_parameter_extent_and_allocation",native_parameter_extent_and_allocation},
        {"distinct_call_problem_logging",distinct_call_problem_logging},
        {"nontrivial_lifetime",nontrivial_lifetime},{"exception_cleanup",exception_cleanup},
        {"reverse_cleanup_order",reverse_cleanup_order}}};
    for(const auto& [name,test]:tests)try{test();std::cout<<"PASS "<<name<<'\n';}
        catch(const std::exception& e){++failures;std::cout<<"FAIL "<<name<<": "<<e.what()<<'\n';}
    std::cout<<tests.size()-failures<<"/"<<tests.size()<<" adapter groups passed\n";
    return failures?1:0;
}
