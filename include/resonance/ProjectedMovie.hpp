#pragma once
#include "resonance/Narration.hpp"
#include <utility>

namespace resonance {
// These scenes can hold Sequencer at a caption wait while a movie advances.
// Match the visible movie to its own live event. Do not borrow another
// projection or fall back to the parked event clock if either is ambiguous.
struct ProjectedMovie {
    std::string_view sequence,source,vp9;
    std::optional<NarrationClock> owner,projection;
    unsigned owners{},projections{};
    bool observe(NarrationClock& sample) {
        const bool event=sample.scene==sequence;
        if(!event&&sample.scene!=source&&sample.scene!=vp9)return false;
        if(sample.valid&&(sample.playing||sample.paused)) {
            if(event){++owners;owner=std::move(sample);}
            else {++projections;projection=std::move(sample);}
        }
        return true;
    }
    void append_to(std::vector<NarrationClock>& clocks) {
        if(owners!=1||projections!=1)return;
        projection->scene=std::move(owner->scene);
        projection->session=std::move(owner->session);
        clocks.push_back(std::move(*projection));
    }
};
}
