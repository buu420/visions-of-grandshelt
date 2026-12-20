#pragma once

#include <atomic>
#include <cstdint>
#include <string_view>

namespace resonance::unreal {

struct NativeGameBuild {
    std::string_view executable_sha256;
    unsigned steam_build_id;
    std::uintptr_t name_find, name_to_string, allocator, object_chunks, process_event;
    std::uintptr_t engine_tick, walking_tick, walking_apply, ice_apply;
    std::uintptr_t navigation_select, navigation_construct, navigation_destroy, navigation_find;
    std::uintptr_t navigation_project, navigation_corner_offset, recast_path_vtable, collision_profile;
    std::uintptr_t rich_text_vtable, text_layout_vtable;
    std::uintptr_t tutorial_console_widget, tutorial_pc_widget;
    std::uintptr_t tutorial_console_slate, tutorial_pc_slate, tutorial_display;
};

// Addresses were verified against the two named Steam executables. The live
// reflection, ownership and instruction checks still apply after admission.
inline constexpr NativeGameBuild steam_24250053{
    .executable_sha256 = "b8c588e46ebadbe37feca7bdf2da0ae63a8538099d14a53ec0c2241b086e5ffa",
    .steam_build_id = 24250053,
    .name_find = 0x1371d00,
    .name_to_string = 0x1382f90,
    .allocator = 0x9c95350,
    .object_chunks = 0x9d84dd0,
    .process_event = 0x1592e30,
    .engine_tick = 0x3c75120,
    .walking_tick = 0x50e8830,
    .walking_apply = 0x50e97e0,
    .ice_apply = 0x50e91c0,
    .navigation_select = 0x35bfc40,
    .navigation_construct = 0x4a148f0,
    .navigation_destroy = 0x4a16a20,
    .navigation_find = 0x4a24610,
    .navigation_project = 0x4a26ca0,
    .navigation_corner_offset = 0x4a5b630,
    .recast_path_vtable = 0x84c0280,
    .collision_profile = 0x3a7c540,
    .rich_text_vtable = 0x7880748,
    .text_layout_vtable = 0x78753a0,
    .tutorial_console_widget = 0x83ad740,
    .tutorial_pc_widget = 0x83aa350,
    .tutorial_console_slate = 0x83b3b20,
    .tutorial_pc_slate = 0x83b31d0,
    .tutorial_display = 0x83b3818,
};

inline constexpr NativeGameBuild steam_27109489{
    .executable_sha256 = "b0b3829b3aceeba7767656b7ede8aff6eb4c6e4d565e543b3ed15a3488e84221",
    .steam_build_id = 27109489,
    .name_find = 0x1371dc0,
    .name_to_string = 0x1383050,
    .allocator = 0x9c9a4d0,
    .object_chunks = 0x9d89f50,
    .process_event = 0x1592e00,
    .engine_tick = 0x3c758f0,
    .walking_tick = 0x50eb3a0,
    .walking_apply = 0x50ec350,
    .ice_apply = 0x50ebd30,
    .navigation_select = 0x35c0400,
    .navigation_construct = 0x4a158b0,
    .navigation_destroy = 0x4a179e0,
    .navigation_find = 0x4a255c0,
    .navigation_project = 0x4a27c50,
    .navigation_corner_offset = 0x4a5c620,
    .recast_path_vtable = 0x84c4020,
    .collision_profile = 0x3a7cca0,
    .rich_text_vtable = 0x7884518,
    .text_layout_vtable = 0x78790f0,
    .tutorial_console_widget = 0x83b1440,
    .tutorial_pc_widget = 0x83ae050,
    .tutorial_console_slate = 0x83b7820,
    .tutorial_pc_slate = 0x83b6ed0,
    .tutorial_display = 0x83b7518,
};

inline constexpr const NativeGameBuild* native_build_for_executable(std::string_view sha256) {
    if (sha256 == steam_27109489.executable_sha256) return &steam_27109489;
    if (sha256 == steam_24250053.executable_sha256) return &steam_24250053;
    return nullptr;
}

namespace detail {
inline std::atomic<std::uintptr_t> native_image_base{};
inline std::atomic<const NativeGameBuild*> native_image_build{};
}

inline void bind_native_game_image(std::uintptr_t base, const NativeGameBuild& build) {
    detail::native_image_build.store(&build, std::memory_order_relaxed);
    detail::native_image_base.store(base, std::memory_order_release);
}

inline std::uintptr_t native_game_address(std::uintptr_t NativeGameBuild::* member) {
    const auto base = detail::native_image_base.load(std::memory_order_acquire);
    const auto* build = detail::native_image_build.load(std::memory_order_relaxed);
    return base && build ? base + (build->*member) : 0;
}

}
