#pragma once
// The user's own Nord OS images (bank0_CODE.bin under content/, never committed), read whole: the
// Stage 4's for the WAVE tables (wave_bank.h), the Wave 2's for its wave tables (w2_wavetable.h).

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace nordvst::synth {

// `path` as UTF-8, for the error texts: string() throws on a path the code page lacks.
inline std::string shownPath(const std::filesystem::path& path) {
    const std::u8string u8 = path.u8string();
    return {reinterpret_cast<const char*>(u8.c_str()), u8.size()};
}

// The image at `path`. Empty, with why in `error`, when it cannot be read; `absent` is what to say
// of a missing file.
inline std::vector<std::uint8_t> readOsImage(const std::filesystem::path& path, const std::string& absent, std::string& error) {
    constexpr std::uintmax_t kMaxImage = 64u << 20;   // the Stage 4's is 5.5 MB, the Wave 2's 3.9
    const std::string shown = shownPath(path);
    std::error_code ec;
    const std::uintmax_t size = std::filesystem::file_size(path, ec);
    if (ec) {
        error = shown + ": absent; " + absent;
        return {};
    }
    if (size > kMaxImage) {
        error = shown + ": too big to be a bank0_CODE image";
        return {};
    }
    std::vector<std::uint8_t> code(static_cast<std::size_t>(size));
    std::ifstream in(path, std::ios::binary);
    if (!in.read(reinterpret_cast<char*>(code.data()), std::streamsize(size))) {
        error = shown + ": unreadable";
        return {};
    }
    return code;
}

}  // namespace nordvst::synth
