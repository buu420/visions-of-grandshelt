#include "../src/WalkingLane.hpp"
#include <array>
#include <iostream>

using namespace resonance;

int main() {
    int failed=0;
    auto expect=[&](Vec3 start,std::span<const Vec3> route,std::size_t next,const char* label,double reach=8.) {
        const auto result=onward_lane(start,route,100.,reach);
        if(result.data()!=route.subspan(next).data()||result.size()!=route.size()-next) {
            std::cerr<<"Unexpected lane join: "<<label<<std::endl;
            ++failed;
        }
    };
    constexpr std::array wandering{Vec3{5200,50120,5102.27},Vec3{5490,50124,5122},
        Vec3{6048,50136,5302.15},Vec3{7640,50172,5302.15},Vec3{8682,50196,5320},Vec3{9072,50204,5502.15}};
    expect({6734.625,50553.996,5302.03},wandering,3,"outer trail first loss");
    expect({6967.381,50667.845,5302.03},wandering,3,"outer trail side of lane");
    expect({6723.84,50202.277,5302.1},wandering,3,"avoid a backwards turn");
    expect({7850,50202,5302.1},wandering,4,"continue past the wall");
    expect({6930,50560,4900},wandering,0,"different floor");
    expect({6930,51900,5302},wandering,0,"outside the lane");
    expect({0,50000,5102},wandering,0,"original entrance");
    constexpr std::array lower{Vec3{-2225.84,-36620.57,2.15},Vec3{-2028.19,-36600.46,2.15},
        Vec3{2633.35,-36330,2.15},Vec3{2644.25,-36329.34,2.15}};
    for(double x:{-1170.05,-650.,-494.,-432.,48.,566.55,1104.,1625.})
        expect({x,-36633.59,2.15},lower,2,"lower Forest Path");
    constexpr std::array upper{Vec3{-4952.13,44590,102.15},Vec3{-2054.19,44590,102.15},
        Vec3{-1660.35,44408.65,102.15},Vec3{-1470,44033.15,102.15},Vec3{-1215.17,40121.69,102.15}};
    expect({-3491.22,44556.4,102.15},upper,1,"trail after save point");
    expect({-1499.84,42607.06,102.15},upper,4,"final approach");
    expect({-1499.84,40953.77,102.15},upper,4,"last gap before event");
    expect({-1800,44350,102.15},upper,0,"short corner retains its checks");
    constexpr std::array mountain{Vec3{-3900,-17435,38},Vec3{-4496,-17480,39.05},
        Vec3{-4850,-17497,35.97},Vec3{-5149,-17534,35.97},Vec3{-5434,-17530,34.37}};
    expect({-4845.33,-17525.89,35.97},mountain,2,"clear the first rock",3.);
    expect({-5031.8,-17510.9,35.97},mountain,3,"approach to mountain bend",3.);
    expect({-4973.4,-17389.86,35.97},mountain,3,"off-centre mountain approach",3.);
    constexpr std::array lifts{Vec3{45,102750,652.15},Vec3{45,102750,652.15},
        Vec3{45,100850,652.15},Vec3{-455,100850,657.25}};
    expect({45,102300,652.8},lifts,2,"keep moving toward the next lift");
    expect({45,101900,652.5},lifts,2,"do not return to the previous elevator");
    expect({45,101900,1152.5},lifts,0,"same aisle on another floor");
    expect({},std::span<const Vec3>{},0,"no turns");
    return failed?1:0;
}
