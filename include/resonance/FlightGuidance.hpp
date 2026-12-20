#pragma once
#include <algorithm>
#include <cmath>
#include <optional>

namespace resonance {
// One instance per manual flight beacon. All distances are horizontal metres.
// The first sample is covered by the activation announcement.
class FlightProgress {
    static int band(double metres) {
        return metres<=5?0:metres<=15?1:metres<=50?2:metres<=100?3:metres<=200?4:5;
    }
    int spoken_direction_{},pending_direction_{},closest_band_{};
    double last_cue_{},since_turn_{},closest_{};
    std::optional<bool> landing_;
    bool started_{},away_{};
public:
    bool observe(double now,double degrees,double metres,std::optional<bool> landing) {
        if(!std::isfinite(now)||!std::isfinite(degrees)||!std::isfinite(metres)||metres<0.)return false;
        const auto direction=static_cast<int>(std::lround(std::remainder(degrees,360.)/45.))&7;
        if(!started_) {
            started_=true;
            closest_=metres;
            closest_band_=band(metres);
            spoken_direction_=pending_direction_=direction;
            since_turn_=last_cue_=now;
            landing_=landing;
            return false;
        }
        if(direction!=pending_direction_) {
            pending_direction_=direction;
            since_turn_=now;
        }
        if(metres<closest_) {closest_=metres;away_=false;}
        const bool turn=direction!=spoken_direction_&&now-since_turn_>=.4;
        const bool terrain=metres<=8.&&landing&&landing!=landing_;
        const bool away=!away_&&metres>=closest_+4.;
        if(now-last_cue_<(terrain?1.:2.)||(!turn&&!terrain&&!away&&band(metres)>=closest_band_))return false;
        if(away)away_=true;
        closest_band_=std::min(closest_band_,band(metres));
        last_cue_=now;
        spoken_direction_=direction;
        landing_=landing;
        return true;
    }
};
}
