#pragma once

#include <filesystem>
#include <set>
#include <string>
#include <string_view>

namespace resonance {
// The runtime supplies a confirmed native save identity. Only the mod owns
// these files. Changing the active save cannot reset or copy another history.
class DescriptionHistory {
public:
    explicit DescriptionHistory(std::filesystem::path folder);
    void select_save(std::string_view identity);
    bool continue_save(std::string_view identity);
    [[nodiscard]] std::string_view save() const { return save_; }
    static bool tracks(std::string_view scene);
    [[nodiscard]] bool heard(std::string_view scene) const { return heard_.contains(scene); }
    bool allow_run(std::string_view scene, std::string_view session, bool repeat_battle_skills=false);
    bool remember(std::string_view scene);
    bool reset_battle(std::string_view expected_save);

private:
    using Scenes = std::set<std::string, std::less<>>;
    std::filesystem::path folder_;
    std::string save_;
    Scenes heard_;
    std::string run_scene_, run_session_;
    bool run_allowed_{};
    [[nodiscard]] std::filesystem::path file() const;
    bool write(const Scenes&) const;
};
}
