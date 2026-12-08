#pragma once

#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

namespace resonance {

enum class ReaderStart { Waiting, Ready, Unsupported, Failed };

// Reads the reader log from its first byte. Each line starts with the
// GetTickCount64 value it was written at; only lines from `started` to `now`
// count, so lines from an earlier launch kept in the file are ignored. The tick
// restarts at boot, so an older session can still fall in that range: each
// START line clears what came before it, and the first result after the last
// START line wins.
inline ReaderStart reader_start(const std::filesystem::path& log, std::uint64_t started, std::uint64_t now) {
    std::ifstream file(log, std::ios::binary);
    std::string line;
    auto result = ReaderStart::Waiting;
    while (std::getline(file, line)) {
        std::uint64_t tick{};
        const auto parsed = std::from_chars(line.data(), line.data() + line.size(), tick);
        if (parsed.ec != std::errc{} || tick < started || tick > now) continue;
        if (line.find(" START ") != std::string::npos) result = ReaderStart::Waiting;
        else if (result != ReaderStart::Waiting) continue;
        else if (line.find("HOOK native Unreal bindings verified on the game thread") != std::string::npos)
            result = ReaderStart::Ready;
        else if (line.find("ERROR unsupported game executable") != std::string::npos) result = ReaderStart::Unsupported;
        else if (line.find(" ERROR ") != std::string::npos) result = ReaderStart::Failed;
    }
    return result;
}

}
