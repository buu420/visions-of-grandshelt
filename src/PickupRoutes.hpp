#pragma once
#include "ChapterFiveLibrary.hpp"
#include "resonance/PickupStep.hpp"

// These directions describe same-map links to an active field target,
// never world destinations. A link still has to pass live actor, condition,
// destination and walking checks before it can drive movement.
namespace resonance::pickups {
using enum PickupStep::Kind;
inline PickupStep gate(int id,int point,int door=-1) {return {Passage,id,point,door};}
inline PickupStep ladder(int id,bool down=false) {return {Ladder,id,down?1:0};}
inline PickupStep lift(int id,int height,int call=-1) {return {Lift,id,height,call};}
// The middle trail in Dragon's Maw doubles back to the west of the
// entrance. Its first chest is south of the lower barrier, but the only
// way there crosses that barrier. The upper trail spans the full width.
inline int maw_section(Vec3 p) {
    if(p.y>=-5895.)return 2;
    return p.x>2600.&&p.y<-12650.?0:1;
}
template<class Blocked>
PickupStep maw_step(Vec3 feet,Vec3 goal,Blocked blocked) {
    const int from=maw_section(feet),to=maw_section(goal);
    // A monster can only stop travel to the next section while its
    // matching collision volume is enabled. Never send the player back
    // to a fight on a section they already passed.
    for(int i=from;i<to;++i)
        if(blocked(i))return {Monster,i,0,-1,3010};
    return {};
}
// Mt. Thunderclap's middle ledge lies above the main trail. Its ladders
// can only be lowered from the landing at the top. Area 3 is the high trail.
enum class Trail { Main, Middle, High };
inline PickupStep thunderclap(int area,Vec3 feet,Trail goal,bool trail_ladder,bool shortcut,bool upper_ladder) {
    if(area==3&&goal!=Trail::High)return upper_ladder?ladder(2,true):PickupStep{Rope,19};
    if(area==1&&goal!=Trail::Middle) {
        if(goal==Trail::High&&upper_ladder)return ladder(2);
        return trail_ladder?ladder(1,true):PickupStep{Rope,18};
    }
    if(area!=0||goal==Trail::Main)return {};
    const bool entrance=feet.x<2300.&&feet.z<500.&&feet.y>-2600.;
    if(goal==Trail::Middle||upper_ladder) {
        if(shortcut&&entrance)return ladder(3);
        if(trail_ladder)return ladder(1);
    }
    if(entrance)return {TrailExit,0};
    return {ReturnSave,12};
}
inline PickupStep library_route(Vec3 p,std::optional<chapter_five::library::Floor> goal,bool upper=true) {
    using namespace chapter_five::library;
    const auto floor=floor_at(p);
    if(!floor||!goal)return {};
    if(*floor==Floor::ForbiddenWing) {
        const bool above=ledge_above_save(p);
        if(*goal==*floor)return above==upper?PickupStep{}:ladder(6,above);
        return above?ladder(6,true):gate(0,2);
    }
    const auto leg=landing_toward(*floor,*goal);
    if(!leg)return {};
    if(*leg==Leg::Portal)return gate(2,4000);
    const auto* link=connection(*leg);
    if(!link)return {};
    return {Library,static_cast<int>(*leg),*floor==link->first?0:1};
}
// Some disconnected ledges share one navigation volume and some lifts
// must be called to this side. The return leg depends on the player's feet
// and the selected destination, never on an item still being present.
inline PickupStep between(int map,Vec3 p,Vec3 goal) {
    const auto [x,y,z]=p;
    if(map==2040&&y<2000.&&goal.y<2000.&&z>750.&&goal.z<650.)
        return ladder(y<-1500.?2:3,true);
    if(map==2120&&x>1600.&&y<-1200.&&y>-3200.&&z>675.&&goal.z<675.)return ladder(7,true);
    if(map==3060&&goal.y<2500.&&y>6000.) {
        if(z<500.&&z>-500.)return gate(4,100);
        if(z>1400.&&z<1900.)return y<11100.?lift(72,1630,12):lift(73,1630,14);
        if(z>650.&&z<950.&&x>1600.&&x<2500.&&y>8600.&&y<11000.)return ladder(59);
    }
    if(map==3100&&goal.y>4350.&&goal.y<6900.&&goal.z<700.) {
        if(y>9000.&&y<15000.) {
            if(z<800.)return gate(13,13);
            if(z>1550.)return ladder(0,true);
        }
        if(y<0.&&y>-11000.) {
            if(z<680.)return gate(16,17);
            if(z>950.)return ladder(2,true);
        }
        if(y>1800.&&y<8500.&&z>700.&&z<1600.)return gate(14,15);
    }
    if(map==3180&&goal.y>-7100.) {
        if(y<-22500.&&y>-29000.)return gate(2,6001);
        if(y<-10000.&&y>-19000.)return gate(goal.y<-3900.?7:0,goal.y<-3900.?3182:3191);
    }
    if(map==3240&&goal.y>10000.&&y<5000.&&y>-5000.) {
        // The south alcove is cut off from the ramp even at the same
        // height. Cross beneath it and come up on the north side.
        if(y<-1050.&&x>-3250.&&x<-1200.&&z>-1800.&&z<-1300.)return ladder(1,true);
        if(z>-2000.)return gate(4,4);
        if(z>-4500.&&z<-2550.)return ladder(0);
    }
    if(map==3271) {
        if(y<-27000.&&goal.y>35000.)return gate(0,2);
        if(y>35000.&&goal.y<-27000.)return gate(3,1);
    }
    return {};
}
inline PickupStep toward(int map,int id,bool shard,Vec3 p) {
    if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))return {};
    if(map==3190)return library_route(p,chapter_five::library::pickup_floor(id,shard));
    if(!shard)return {};
    const auto [x,y,z]=p;
    if(map==2040&&y<2000.) {
        if(id==8&&z<650.)return ladder(2);
        if(id==9&&z>750.)return ladder(y<-1500.?2:3,true);
    }
    if(map==2120&&id==11) {
        if(y>4500.)return gate(2,1);
        if(y<-6500.)return gate(3,2);
        if(z<675.)return ladder(7);
    }
    if(map==3060) {
        if(id==71&&y>6000.&&z<500.)return gate(4,100);
        if(id==79||id==78) {
            if(y<2500.)return gate(0,1);
            if(z<500.)return lift(73,30,11);
            if(id==78&&z>1400.&&y<12500.)return ladder(59,true);
        }
    }
    if(map==3070&&id>=59&&id<=61&&z<1150.&&y>35600.&&y<39000.&&x<7040.)return lift(71,800,55);
    if(map==3080) {
        if(y>-2900.&&y<3200.&&z<575.) {
            if(id==38)return gate(0,1);
            if(id==40)return gate(16,9);
            if(id==39)return ladder(0); // Use the long way if the shortcut is still tied up.
        }
        if(id==40) {
            if(y<-3200.&&y>-7700.)return gate(1,11);
            if(y<-7800.&&y>-11000.) {
                if(z<525.)return ladder(1);
                if(z<950.)return ladder(2);
                if(z>1600.)return ladder(3,true);
            }
        }
        if((id==38||id==39)&&y>9300.&&y<14000.&&x<850.)return {Boat,44};
        if(id==39) {
            if(y>9300.&&y<14000.)return gate(5,10000);
            if(y>36500.&&y<41500.)return gate(6,10002);
            if(y>65000.&&y<70000.)return gate(12,5);
        }
        if(id==39&&y>15000.&&y<20100.)return gate(15,8);
        if(id==38&&y>36500.&&y<41500.)return gate(4,10001);
    }
    if(map==3100&&id>=11&&id<=13) {
        if(y>4400.&&y<6800.&&z<725.)return gate(12,12);
        if(y>9000.&&y<15000.) {
            if(z>1550.)return id==11?ladder(0,true):gate(1,14);
            if(z>1100.)return ladder(1);
            if(id!=11)return ladder(0);
        }
        if(y>1800.&&y<8500.&&z>700.&&z<1600.)return id==11?gate(14,15):gate(15,16);
        if(y<0.&&y>-11000.) {
            if(z<680.&&id==13)return ladder(2);
            if(z>950.&&id==12)return ladder(2,true);
            if(z<680.&&id==11)return gate(16,17);
        }
    }
    if(map==3110&&id>=58&&id<=60) {
        if(y>20500.&&y<24600.)return gate(9,1);
        if(y>29000.&&y<35500.) {
            if(z>-350.)return ladder(2,true);
            if(z>-900.)return ladder(30,true);
            if(id==59&&z>-1450.)return gate(7,18);
            if(id==59&&z>-2250.)return y<31650.?gate(7,18):gate(16,15);
            if(id==58&&z<-2250.&&z>-3050.)return ladder(1,true);
        }
    }
    if(map==3140&&id==11) {
        if(x<-6200.&&y<9100.&&y>6800.&&z>-980.)return ladder(0,true);
        if(y>9700.||(x>-4430.&&y>6900.))return {Door,18};
    }
    if(map==3180&&(id==13||id==14)) {
        if(y>-3300.&&id==14)return gate(8,3192);
        if(y<-3900.&&y>-7100.&&id==14)return gate(11,3195);
        if(y<-10000.&&y>-19000.)return id==14?gate(9,6000):gate(7,3182);
        if(y<-22500.&&y>-29000.&&id==13)return gate(2,6001);
    }
    if(map==3240&&id>=8&&id<=10) {
        if(y>10000.)return gate(3,3);
        if(id==10&&y>-5000.&&y<5000.&&z<-2550.&&z>-4500.)return ladder(1);
    }
    if(map==3271) {
        if(y<-27000.&&id==1)return gate(0,2);
        if(y>35000.&&id==2)return gate(3,1);
    }
    if(map==3280&&(id==124||id==125||id==126)) {
        if(y<-166000.&&y>-178000.&&z<3900.)return gate(5,9000);
        if(y<-88000.&&y>-94000.)return gate(7,8001);
        if(id==126) {
            if(y>6500.&&y<19000.)return gate(2,10001);
            if(y<-290000.&&z>2900.)return gate(11,30003);
            if(y<-122000.&&y>-129000.)return gate(9,30001);
            if(y<-165000.&&y>-173000.&&z>5000.)return gate(3,10004);
        }
    }
    return {};
}
}
