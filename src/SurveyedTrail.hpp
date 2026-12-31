#pragma once
#include "resonance/Core.hpp"
#include <cmath>
#include <initializer_list>
#include <span>
#include <vector>

namespace resonance::surveyed {
// A trail follows the main path up to a junction, then an optional
// branch. Only the selected turns are copied. No turn authorizes input
// until the caller validates the live volume, floor and capsule sweeps.
using Points=std::span<const Vec3>;
struct Trail {
    Points path,branch{};
    std::size_t size() const {return path.size()+branch.size();}
    Vec3 operator[](std::size_t i) const {return i<path.size()?path[i]:branch[i-path.size()];}
};
inline std::vector<Vec3> join(Vec3 feet,Trail goal,std::span<const Trail> trails) {
    if(!goal.size())return {};
    const Trail* start=nullptr;
    std::size_t at=0;
    double nearest=950.;
    for(const auto& trail:trails)for(std::size_t i=0;i<trail.size();++i) {
        const auto p=trail[i];
        const double distance=std::hypot(feet.x-p.x,feet.y-p.y,feet.z-p.z);
        if(distance<nearest) {
            nearest=distance;
            start=&trail;
            at=i;
        }
    }
    if(!start)return {};
    std::size_t fork=0;
    while(fork<at&&fork+1<goal.size()) {
        const auto a=(*start)[fork+1],b=goal[fork+1];
        if(a.x!=b.x||a.y!=b.y||a.z!=b.z)break;
        ++fork;
    }
    std::vector<Vec3> turns;
    for(auto i=at;i>fork;--i)turns.push_back((*start)[i]);
    for(auto i=fork;i<goal.size();++i)turns.push_back(goal[i]);
    return turns;
}
}
