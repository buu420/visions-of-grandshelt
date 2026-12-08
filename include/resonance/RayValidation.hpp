#pragma once
#include <array>
#include <chrono>
#include <cstddef>
#include <optional>
namespace resonance {
// Work done by the native mesh rays of one ground check. ray_us is the wall
// time of whole ray calls, validation included; validate_us is the part spent
// in full pointer validation. rays counts native ray calls, reverse retries
// included; validations counts full validations. max_ray_us is the slowest
// single ray call.
struct RayStats {std::size_t rays{},validations{};double ray_us{},validate_us{},max_ray_us{};};
// The native pointers a mesh ray reads before it calls the game: the ray
// callback, the default filter object and controller, and the controller's
// vtable with its destroy and erase entries.
using RaySlots=std::array<const void*,6>;
// Pointer validation for the rays of one synchronous check on the game thread.
// Every ray reads its slots again. A full validation runs on the first ray and
// again whenever a slot changes.
class RayValidation {
public:
    template<class Validate> bool check(const RaySlots& slots,Validate&& validate) {
        if(passed_&&*passed_==slots)return true;
        passed_.reset();
        const auto started=std::chrono::steady_clock::now();
        const bool passed=validate(slots);
        stats.validate_us+=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-started).count();
        ++stats.validations;
        if(passed)passed_=slots;
        return passed;
    }
    RayStats stats;
private:
    // Only slots that passed are kept. A failed validation is never reused.
    std::optional<RaySlots> passed_;
};
}
