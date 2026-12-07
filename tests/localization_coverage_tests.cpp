// Checks the translation catalogs against the English strings in the code.
// A literal tr or trf key needs a row, a row needs a source string, and every
// catalog holds the same keys. Labels that reach tr through a variable are only
// checked as source strings, not as required rows.

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

namespace {
namespace fs=std::filesystem;

// Literal keys that have no catalog row yet; players hear English for these.
// When a key gets its translated rows, remove it here. This list must shrink
// to zero: never add a new key to it.
const std::set<std::string> known_missing{
    "Ladder to the castle passage",
    "Door to Siren's Tower",
    "Turn order. {0}",
    "Next round. {0}",
    "Turn order is unavailable.",
    "Walking route is {0} metres.",
    "The current room in Mitra could not be verified.",
    "The current passage or door at Rain's house could not be verified.",
    "The door from this house to the village could not be verified.",
    "The village inn entrance could not be verified.",
    "The door from the inn to the village could not be verified.",
    "The next passage in Kolobos Ruins could not be verified here.",
    "The next passage in Siren's Tower could not be verified here.",
    "The next passage in Mobliz Shipyard could not be verified here.",
    "The main entrance to Mt. Thunderclap could not be verified here.",
    "The passage across Mt. Thunderclap could not be verified here.",
    "The ladder into the castle passage could not be verified.",
    "Esper",
    "Sealing Stone",
    "Tracked",
    "Move toward the ladder. Use the game's interaction control, then hold Down to climb down.",
    "Move {0} onto the ladder. Use the game's interaction control, then hold Down to climb down.",
    "At the bottom, move {0} one step to clear the ladder.",
    "No reachable raft exit could be verified.",
    "At {0}. Step onto the platform to ride it.",
    "At the door. Start navigation again when it opens.",
    "At the door. Walk {0} through it, then start navigation again.",
    "Automatic walking paused before quicksand.",
    "Automatic walking paused. {0}",
    "Main Menu",
    "F11 reads the displayed battle turn order. F4 or right-stick click stops combat announcements. "
    "Use the up and down arrows or D-pad to review victory results.",
    "In the Main Menu, Home and End choose a party member to review. F1 reads their status, F2 reads HP, and F3 reads MP.",
    "The map no longer shows this marker.",
    "First, go to the door. {0}",
    "Waiting for a walking route.",
};

// Rows with no exact source string. Three are older wordings of current strings;
// "Ability" may be a label read from the game. Remove each row, or this entry,
// once the maintainer decides. This list must shrink to zero as well.
const std::set<std::string> known_unmatched_rows{
    "Ability",
    "F4 or right-stick click stops combat announcements. Use the up and down arrows or D-pad to review victory results.",
    "Passage to the third pool",
    "Steer the raft with the game's movement controls. Use manual guidance for the Story crossing.",
};

struct Source {
    std::set<std::string> literals;
    std::set<std::string> tr_keys;
};

std::string read_file(const fs::path& path) {
    std::ifstream in(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
}

bool identifier_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c=='_';
}

std::size_t skip_space(const std::string& text,std::size_t at) {
    while (at<text.size() && std::isspace(static_cast<unsigned char>(text[at]))) ++at;
    return at;
}

// Reads adjacent string literals from the opening quote at `at`. Each piece and
// the joined text become source strings. Returns the position after the last one.
std::size_t read_literals(const std::string& text,std::size_t at,Source& source,std::string& joined) {
    joined.clear();
    while (at<text.size() && text[at]=='"') {
        std::string piece;
        for (++at; at<text.size() && text[at]!='"'; ++at) {
            if (text[at]!='\\' || at+1>=text.size()) { piece+=text[at]; continue; }
            const char escaped=text[++at];
            piece+=escaped=='n' ? '\n' : escaped=='t' ? '\t' : escaped=='r' ? '\r' : escaped=='0' ? '\0' : escaped;
        }
        source.literals.insert(piece);
        joined+=piece;
        at=skip_space(text,at+1);
    }
    source.literals.insert(joined);
    return at;
}

void scan(const std::string& text,Source& source) {
    std::string joined;
    for (std::size_t at=0; at<text.size();) {
        const char c=text[at];
        const char next=at+1<text.size() ? text[at+1] : '\0';
        if (c=='/' && next=='/') {
            at=text.find('\n',at);
        } else if (c=='/' && next=='*') {
            at=text.find("*/",at+2);
            if (at!=text.npos) at+=2;
        } else if (c=='\'') {
            for (++at; at<text.size() && text[at]!='\''; ++at)
                if (text[at]=='\\') ++at;
            ++at;
        } else if (c=='"') {
            at=read_literals(text,at,source,joined);
        } else if (identifier_char(c)) {
            const auto start=at;
            while (at<text.size() && identifier_char(text[at])) ++at;
            const auto name=text.substr(start,at-start);
            if (name!="tr" && name!="trf") continue;
            auto open=skip_space(text,at);
            if (open>=text.size() || text[open]!='(') continue;
            open=skip_space(text,open+1);
            if (open>=text.size() || text[open]!='"') continue;
            at=read_literals(text,open,source,joined);
            source.tr_keys.insert(joined);
        } else {
            ++at;
        }
        if (at==text.npos) break;
    }
}

Source scan_sources(const fs::path& root) {
    Source source;
    for (const auto& [folder,extensions] : std::vector<std::pair<fs::path,std::set<std::string>>>{
             {root/"src",{".cpp",".hpp"}},{root/"include"/"resonance",{".hpp"}}})
        for (const auto& entry : fs::directory_iterator(folder))
            if (entry.is_regular_file() && extensions.contains(entry.path().extension().string()))
                scan(read_file(entry.path()),source);
    return source;
}

// Returns the keys of one catalog in file order. Rows end in LF or CRLF.
std::vector<std::string> catalog_keys(const fs::path& file) {
    const auto text=read_file(file);
    std::vector<std::string> keys;
    std::size_t start=text.find('\n');
    while (start!=text.npos && start+1<text.size()) {
        const auto end=text.find('\n',start+1);
        auto line=text.substr(start+1,(end==text.npos ? text.size() : end)-start-1);
        if (!line.empty() && line.back()=='\r') line.pop_back();
        if (!line.empty()) keys.push_back(line.substr(0,line.find('\t')));
        start=end;
    }
    return keys;
}

int failures=0;

void fail(const std::string& message,const std::string& key) {
    ++failures;
    std::cerr<<message<<": \""<<key<<"\"\n";
}
}

int main(int argc,char** argv) {
    if (argc!=2) {
        std::cerr<<"Usage: localization_coverage_tests <source directory>\n";
        return 2;
    }
    const fs::path root=argv[1];
    const auto source=scan_sources(root);
    std::set<std::string> reference;
    fs::path reference_file;
    int catalogs=0;
    for (const auto& entry : fs::directory_iterator(root/"assets"/"Localization")) {
        if (entry.path().extension()!=".tsv") continue;
        ++catalogs;
        const auto keys=catalog_keys(entry.path());
        const std::set<std::string> unique(keys.begin(),keys.end());
        if (unique.size()!=keys.size()) fail("Duplicate key in "+entry.path().filename().string(),"");
        if (reference_file.empty()) {
            reference=unique;
            reference_file=entry.path().filename();
            continue;
        }
        const auto name=entry.path().filename().string();
        for (const auto& key : unique)
            if (!reference.contains(key)) fail(name+" has a key that "+reference_file.string()+" lacks",key);
        for (const auto& key : reference)
            if (!unique.contains(key)) fail(name+" lacks a key that "+reference_file.string()+" has",key);
    }
    if (catalogs!=7) fail("Expected 7 language catalogs, found "+std::to_string(catalogs),"");
    for (const auto& key : reference)
        if (!source.literals.contains(key) && !known_unmatched_rows.contains(key)) fail("Catalog row has no source string",key);
    for (const auto& key : known_unmatched_rows) {
        if (!reference.contains(key)) fail("Row is gone; remove it from known_unmatched_rows",key);
        else if (source.literals.contains(key)) fail("Row now has a source string; remove it from known_unmatched_rows",key);
    }
    for (const auto& key : source.tr_keys)
        if (!reference.contains(key) && !known_missing.contains(key)) fail("tr key has no catalog row",key);
    for (const auto& key : known_missing) {
        if (reference.contains(key)) fail("Key now has a catalog row; remove it from known_missing",key);
        else if (!source.tr_keys.contains(key)) fail("Key is no longer a tr key; remove it from known_missing",key);
    }
    if (source.tr_keys.size()<100) fail("Found too few tr keys; the source scan is broken","");
    std::cout<<source.tr_keys.size()<<" tr keys, "<<reference.size()<<" catalog keys, "
        <<known_missing.size()<<" known missing.\n";
    return failures ? 1 : 0;
}
