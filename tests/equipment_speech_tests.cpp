#include "resonance/EquipmentSpeech.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace resonance;
namespace fs = std::filesystem;

void require(bool ok, const char* reason) { if (!ok) throw std::runtime_error(reason); }

int main() {
    try {
        // Candidate rows: the native "E" mark becomes a spoken word before the
        // row text; the rest of the row (name, quantity, cost) is unchanged.
        require(equipment_candidate_label({"Bronze Plate", true, false, {}}) == "Equipped. Bronze Plate",
            "equipped mark must be spoken as a word before the item");
        require(equipment_candidate_label({"Leather Armor. x 2", true, false, {}}) == "Equipped. Leather Armor. x 2",
            "quantity text must follow the item name");
        require(equipment_candidate_label({"Bronze Plate", false, false, {}}) == "Bronze Plate",
            "an unmarked row must read exactly as displayed");
        require(equipment_candidate_label({"Bronze Plate", false, true, "Rain"}) == "Equipped by Rain. Bronze Plate",
            "another member's portrait must name that member");
        require(equipment_candidate_label({"Bronze Plate", false, true, {}}) == "Equipped by another party member. Bronze Plate",
            "an unresolved portrait must still report the item is worn elsewhere");
        require(equipment_candidate_label({"Bronze Plate", true, true, "Rain"}) == "Equipped. Bronze Plate",
            "the game's own mark wins over a stale portrait flag");
        require(equipment_candidate_label({"", true, false, {}}).empty(), "a blank row must stay blank");

        // Compared stats: only the affected stat and the point difference.
        require(equipment_change_speech({{"Phys. Def.", 5, 8}}) == "Physical Defense increases by 3",
            "a higher value must report the increase");
        require(equipment_change_speech({{"Phys. Def.", 5, 3}}) == "Physical Defense decreases by 2",
            "a lower value must report the decrease");
        require(equipment_change_speech({{"Phys. Def.", 5, 5}}).empty(), "an unchanged stat must stay silent");
        require(equipment_change_speech({{"", 5, 9}}).empty(), "an unnamed stat must not be invented");
        require(equipment_change_speech({{"HP", 432, 502}, {"Phys. Atk.", 21, 21}, {"Mag. Def.", 3, 1}}) ==
            "HP increases by 70. Magic Defense decreases by 2", "several changes must be joined in display order");
        require(equipment_change_speech({{"Atk", 26, 30}, {"Mag atk", 20, 22}, {"Mag.", 10, 11}}) ==
            "Attack increases by 4. Magic Attack increases by 2. Magic increases by 1",
            "shop and equipment abbreviations must speak as full stat labels");
        require(equipment_change_speech({}).empty(), "no comparison must stay silent");

        // Displayed numbers as the native text blocks render them.
        require(displayed_number("999") == 999, "plain digits must parse");
        require(displayed_number("1,234") == 1234, "grouped digits must drop the separator");
        require(displayed_number(" 42 ") == 42, "surrounding spaces must be ignored");
        require(displayed_number("+70") == 70, "a leading plus must be ignored");
        require(displayed_number("-3") == -3, "a leading minus must be kept");
        require(!displayed_number(""), "empty text is not a number");
        require(!displayed_number("Name"), "letters are not a number");
        require(!displayed_number("12 / 34"), "a fraction is not a single number");
        require(!displayed_number("1234567890"), "overlong text is rejected");

        // Localized catalogs keep the placeholders for every new key.
        const auto root = fs::path(__FILE__).parent_path().parent_path() / "assets" / "Localization";
        for (const auto* language : {"de", "es-ES", "fr", "ja", "ko", "zh-Hans", "zh-Hant"}) {
            std::ifstream input(root / (std::string(language) + ".tsv"), std::ios::binary);
            require(input.good(), "language catalog must exist");
            std::string line;
            int found = 0;
            while (std::getline(input, line)) {
                const auto tab = line.find('\t');
                if (tab == line.npos) continue;
                const auto key = line.substr(0, tab);
                if (key == "Equipped" || key == "Equipped by {0}" || key == "another party member" ||
                    key == "{0} increases by {1}" || key == "{0} decreases by {1}") ++found;
            }
            require(found == 5, "every language catalog must translate the equipment speech keys");
        }
    } catch (const std::exception& error) {
        std::cerr << "equipment_speech_tests: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
