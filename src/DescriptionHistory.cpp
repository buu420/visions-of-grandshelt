#include "resonance/DescriptionHistory.hpp"
#include "resonance/Narration.hpp"
#include "AtomicTextFile.hpp"
#include <fstream>
#include <utility>

namespace resonance {
namespace {
constexpr std::string_view format = "Visions of Grandshelt description history 1";
constexpr auto battle = "battle:";
constexpr auto area = "area:";
constexpr std::size_t max_scenes = 4096;

bool belongs_to_history(std::string_view scene) {
    return scene.size() <= 640 && scene.find_first_of("\r\n\t") == std::string_view::npos &&
        ((scene.starts_with(battle) && scene.size() > std::string_view(battle).size()) ||
         (scene.starts_with(area) && scene.size() > std::string_view(area).size()));
}

bool valid_identity(std::string_view identity) {
    return identity.starts_with("save-") && identity.size() > 5 && identity.size() <= 96 &&
        identity.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") ==
            std::string_view::npos;
}
}

DescriptionHistory::DescriptionHistory(std::filesystem::path folder) : folder_(std::move(folder)) {}

std::filesystem::path DescriptionHistory::file() const {
    return folder_ / (save_ + ".txt");
}

void DescriptionHistory::select_save(std::string_view identity) {
    if (!valid_identity(identity)) identity = {};
    if (!identity.empty() && identity == save_) return;
    save_ = identity;
    heard_.clear();
    run_scene_.clear();
    run_session_.clear();
    if (save_.empty()) return;

    std::ifstream input(file(), std::ios::binary);
    std::string line;
    if (!std::getline(input, line) || line != format) return;
    while (heard_.size() < max_scenes && std::getline(input, line))
        if (belongs_to_history(line)) heard_.insert(line);
}

bool DescriptionHistory::tracks(std::string_view scene) {
    return belongs_to_history(scene);
}

bool DescriptionHistory::allow_run(std::string_view scene, std::string_view session, bool repeat_battle_skills) {
    if (!tracks(scene) || session.empty()) return false;
    if (run_scene_ != scene || run_session_ != session) {
        run_scene_ = scene;
        run_session_ = session;
        // Vision finishers are movies. In-engine battle descriptions are
        // keyed to the skill sequence, including Limit Burst cinematics.
        const bool repeat = repeat_battle_skills &&
            (is_vision_finisher_movie(scene) || scene.starts_with("battle:sequence:"));
        run_allowed_ = repeat || !heard(scene);
    }
    return run_allowed_;
}

bool DescriptionHistory::continue_save(std::string_view identity) {
    if (!valid_identity(identity)) return false;
    if (identity == save_) return true;
    auto previous = save_;
    save_ = identity;
    if (write(heard_)) return true;
    save_ = std::move(previous);
    return false;
}

bool DescriptionHistory::write(const Scenes& scenes) const {
    std::string text(format);
    text += '\n';
    for (const auto& scene : scenes) text += scene + '\n';
    return write_atomic_text(file(), text);
}

bool DescriptionHistory::remember(std::string_view scene) {
    if (!tracks(scene)) return false;
    if (heard(scene)) return true;
    if (heard_.size() >= max_scenes) return false;
    heard_.emplace(scene);
    return save_.empty() || write(heard_);
}

bool DescriptionHistory::reset_battle(std::string_view expected_save) {
    if (save_.empty() || expected_save != save_) return false;
    auto remaining = heard_;
    std::erase_if(remaining, [](const auto& scene) { return scene.starts_with(battle); });
    if (!write(remaining)) return false;
    heard_ = std::move(remaining);
    return true;
}
}
