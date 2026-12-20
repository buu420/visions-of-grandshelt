#pragma once
#include "resonance/Core.hpp"
#include <algorithm>
#include <cmath>
#include <span>

namespace resonance {
// A player halfway down a long straight can be outside the join radius
// of both corners. Start the sweep at the forward end of the nearest
// matching leg. This selects candidates only. The pawn must still be able
// to walk every step from its actual position to the live target.
inline std::span<const Vec3> onward_lane(Vec3 start,std::span<const Vec3> turns,
                                         double scale,double join_metres=8.) {
    if(!(scale>0.)||!std::isfinite(scale))return turns;
    double nearest=scale*6.;
    std::size_t next=0;
    for(std::size_t i=1;i<turns.size();++i) {
        const auto a=turns[i-1],b=turns[i];
        const auto x=b.x-a.x,y=b.y-a.y;
        const auto length2=x*x+y*y;
        if(length2<=0.)continue;
        const auto t=std::clamp(((start.x-a.x)*x+(start.y-a.y)*y)/length2,0.,1.);
        const auto gap=std::hypot(start.x-(a.x+t*x),start.y-(a.y+t*y));
        if(gap>nearest||std::abs(start.z-(a.z+t*(b.z-a.z)))>scale*1.25)continue;
        nearest=gap;
        next=t>0.&&t<1.&&length2>scale*scale*join_metres*join_metres?i:0;
    }
    return turns.subspan(next);
}
}
