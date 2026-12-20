// Render a phrase through the sample player to a WAV, so the result can be
// heard rather than only asserted.
//
// The test suite proves properties — finite output, bounded voices, loops that
// outlive their sample. None of that establishes that the instrument sounds
// right, and only listening does.
//
// Usage:
//     nsmp_render <file.nsmp3> <out.wav> [note ...]
//
// With no notes, plays a chord across the instrument's mapped range.

#include "../source/nsmp/player.hpp"

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

std::vector<std::uint8_t> readFile(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void put32(std::ofstream& out, std::uint32_t v) { out.write((const char*)&v, 4); }
void put16(std::ofstream& out, std::uint16_t v) { out.write((const char*)&v, 2); }

void writeWav(const std::filesystem::path& path, const std::vector<float>& left,
              const std::vector<float>& right, int rate) {
    const std::uint32_t frames = std::uint32_t(left.size());
    const std::uint32_t dataBytes = frames * 2u * 2u;  // stereo, 16-bit
    std::ofstream out(path, std::ios::binary);
    out.write("RIFF", 4);
    put32(out, 36u + dataBytes);
    out.write("WAVE", 4);
    out.write("fmt ", 4);
    put32(out, 16);
    put16(out, 1);                      // PCM
    put16(out, 2);                      // channels
    put32(out, std::uint32_t(rate));
    put32(out, std::uint32_t(rate) * 4u);
    put16(out, 4);
    put16(out, 16);
    out.write("data", 4);
    put32(out, dataBytes);
    for (std::uint32_t i = 0; i < frames; ++i) {
        for (float v : {left[i], right[i]}) {
            const float clamped = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
            put16(out, std::uint16_t(std::int16_t(clamped * 32767.0f)));
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "usage: nsmp_render <file.nsmp3> <out.wav> [note ...]\n";
        return 2;
    }
    const auto bytes = readFile(argv[1]);
    if (bytes.empty()) {
        std::cerr << "cannot read " << argv[1] << "\n";
        return 2;
    }
    const auto instrument = nordvst::nsmp::loadInstrument(bytes);
    if (!instrument.ok) {
        std::cerr << "not a readable instrument\n";
        return 1;
    }

    int low = 127, high = 0;
    for (const auto& z : instrument.map.zones) {
        low = std::min(low, z.keyLow);
        high = std::max(high, z.keyHigh);
    }
    std::cout << "zones " << instrument.map.zones.size()
              << ", layout " << instrument.map.layout.name
              << ", keys " << low << ".." << high << "\n";

    std::vector<int> notes;
    for (int i = 3; i < argc; ++i) notes.push_back(std::atoi(argv[i]));
    if (notes.empty()) {
        // A spread chord over the mapped range says more than one note: it
        // exercises several zones at once, which is where a wrong keyboard
        // layout becomes audible.
        const int centre = (low + high) / 2;
        for (int offset : {-24, -12, -5, 0, 4, 7, 12}) {
            const int n = centre + offset;
            if (n >= low && n <= high) notes.push_back(n);
        }
    }

    constexpr double kRate = 48000.0;
    const std::size_t held = std::size_t(kRate * 3.0);
    const std::size_t tail = std::size_t(kRate * 1.5);
    std::vector<float> left(held + tail, 0.0f), right(held + tail, 0.0f);

    nordvst::nsmp::Player player;
    player.prepare(kRate, 512);
    player.setInstrument(&instrument);

    std::cout << "notes:";
    for (int n : notes) {
        std::cout << " " << n;
        player.noteOn(n, 100);
    }
    std::cout << "\nvoices: " << player.activeVoices() << "\n";

    player.render(left.data(), right.data(), held);
    player.allNotesOff();
    player.render(left.data() + held, right.data() + held, tail);

    double peak = 0.0;
    for (std::size_t i = 0; i < left.size(); ++i)
        peak = std::max({peak, double(std::abs(left[i])), double(std::abs(right[i]))});
    std::cout << "peak " << peak << "\n";

    writeWav(argv[2], left, right, int(kRate));
    std::cout << "wrote " << argv[2] << "\n";
    return 0;
}
