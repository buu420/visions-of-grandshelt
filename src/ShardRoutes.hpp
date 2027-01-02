#pragma once
#include "PickupRoutes.hpp"
#include "ChapterSixLab.hpp"
#include "ChapterFiveStory.hpp"

namespace resonance::pickups {
// Shards can remain loaded on both sides of a sealed room. Resolve the
// first action from the player's current floor, then verify its live actor.
// The caller still requires a visible, uncollected shard in the current map.
inline PickupStep wind_shard(int id,int area,Vec3 p) {
    if(id<59||id>61)return {};
    const auto [x,y,z]=p;
    const bool first=id==59;
    // The entrance shard sits on the far lip of the bottom dock. Calling
    // the car creates a walkable crossing, even without riding it.
    if(y>35600.&&y<39000.&&x<8400.&&z<1150.)return lift(71,802,55);
    if(area==3&&x<9000.)return first?lift(71,2802):lift(69,2800);
    if(area==3)return first?lift(69,3192):lift(72,3194,54);
    if(area==2)return ladder(42);
    if(area==4) {
        if(x>=13000.&&x<=14200.&&y<38700.&&z>5100.)return lift(72,5201);
        if(x>=13200.&&x<=14900.&&y>42190.&&z<5050.)return lift(74,4802);
        return lift(73,5203);
    }
    if(x>9300.&&x<11200.&&y>39300.&&y<41200.&&z<1520.)
        return id==61?PickupStep{}:lift(68,1196);
    if((area==1||area==8)&&y>39500.) {
        if(id==60)return {};
        return first?lift(70,2392):lift(68,1992);
    }
    if(area==1&&z<2100.)return first?lift(72,1206,53):lift(70,1592);
    return {};
}
inline PickupStep lab_shard(int id,int area,Vec3 p) {
    using namespace chapter_six_lab;
    using enum Place;
    if(id<34||id>36)return {};
    const bool east=id==35;
    const auto warp=[](int n){return PickupStep{Warp,n};};
    switch(locate(area,p)) {
    case Hall:return east?gate(10,3,42):gate(1,1,41);
    case WestCorridor:return east?gate(8,2):gate(9,11);
    case Card2Room:return {Door,40};
    case WestLab:
        if(east)return gate(14,12);
        if(id==36)return warp(18);
        return {};
    case Containers:return id==36?ladder(3):warp(17);
    case ContainerShelf:return id==36?PickupStep{}:ladder(3,true);
    case FencedConsole:return id==36?ladder(2):warp(17);
    case EastEntry:return east?warp(11):gate(11,4);
    case EastMiddle:return warp(13);
    case EastWestPocket:return warp(14);
    case EastCenterPocket:return warp(9);
    case EastEastPocket:return warp(10);
    case EastLadderWell:return ladder(21);
    case EastReturnShelf:return ladder(20,true);
    case EastUpper:return east?PickupStep{}:gate(13,5);
    case Card3Room:return warp(19);
    case JadeLab:return gate(6,10);
    case UpperLift:return gate(4,8);
    default:return {};
    }
}
inline PickupStep dungeon_shard(int id,int area,Vec3 p) {
    if(id!=2&&id!=3)return {};
    switch(area) {
    case 0:return gate(1,2);
    case 1:return id==2?gate(2,10):gate(3,14);
    case 2:if(id!=2)return gate(4,9);
        if(p.x<460.||p.y<-37100.||p.y>-36100.)return {Door,22};
        break;
    case 3:return id==2?gate(7,4):gate(6,5);
    case 4:return id==2?gate(11,11):gate(12,12);
    case 5:return id==2?gate(5,6):gate(8,15);
    case 6:if(id!=3)return gate(9,13);
        if(p.x<460.||p.y<-71100.||p.y>-70100.)return {Door,12};
        break;
    }
    return {};
}
inline PickupStep shard_link(int map,int id,int area,Vec3 p) {
    const auto [x,y,z]=p;
    if(area<0||!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z))return {};
    switch(map) {
    case 2130:
        if(id<16||id>18)break;
        if(x<0.&&y>14800.&&y<17200.)return gate(0,6000);
        if(x<0.&&y>25000.)return gate(5,10001);
        if((z<3500.)==(id==18))return {Warp,14,id==18?1:2};
        break;
    case 3030:
        if(id>=6&&id<=8&&x<-5200.)return {TowerDoor,12};
        break;
    case 3040:
        if(id==14||id==15) {
            if(area==0&&z<-1000.)return gate(12,2);
            if((area==0||area==5)&&z>-500.)return id==14?PickupStep{Bridge,1}:gate(1,1);
            if(area==7)return gate(2,4);
            if(area==2)return gate(10,9);
            if(area==4)return gate(4,8);
            if(area==3)return ladder(2);
            if((area==1||area==6)&&id==14&&y<10700.&&z>-500.)return {Bridge,6};
        }
        break;
    case 3070:return wind_shard(id,area,p);
    case 3080:
        if(id==40&&y>9300.&&y<14000.)return x<850.?gate(11,2):PickupStep{Boat,45};
        if((id==38||id==39)&&y<-2900.&&y>-7700.)return gate(17,10);
        if((id==38||id==39)&&y<-7800.&&y>-11000.) {
            if(z>1600.)return ladder(3,true);
            if(z>950.)return ladder(2,true);
            if(z>525.)return ladder(1,true);
            return gate(3,12);
        }
        if(id==39&&y>36500.&&y<41500.&&x<1300.)return {Boat,48};
        break;
    case 3130:
        if(id!=45&&id!=46)break;
        if(area==0)return gate(5,3);
        if(y>26500.)return gate(3,6);
        if(id==45&&z<550.)return ladder(30);
        if(id==46&&z>1850.&&y>11800.)return ladder(30,true);
        if(id==45&&z>1850.&&x<2050.&&y>11800.)return {Switch,36};
        if(id==46&&y<9550.&&x>2450.&&z<495.)return ladder(31);
        if(id==46&&x<2400.&&y<13850.&&z<1000.)return {Switch,38};
        break;
    case 3150:return dungeon_shard(id,area,p);
    case 3160:
        if(id==11&&x<30360.&&y<8500.)return {Threshold,16};
        break;
    case 3200:
        if(id>=4&&id<=7&&chapter_five::inside_tower_entrance(p))return {TowerDoor,12};
        break;
    case 3211:
        // Two visits to the camp use different stretches of the same map.
        if(id!=3&&id!=4)break;
        if(y>102000.) {
            if(y>112500.)return id==3?PickupStep{}:gate(9,6006);
            return y>107500.?gate(5,6004):gate(4,6002);
        }
        if(y<0.)return id==3?gate(8,6005):PickupStep{CampExit,1,3213,-1};
        if(y>73500.&&y<81000.&&id==3)return {CampExit,14,4003,-1};
        if(y>87000.&&y<92500.)return gate(3,5003);
        if(y>92500.&&y<97500.)return gate(2,5001);
        break;
    case 3220:return lab_shard(id,area,p);
    }
    return {};
}
}
