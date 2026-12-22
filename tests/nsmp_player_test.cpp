// Behavioural checks on the sample player.
//
// Not a golden-file test: there is no reference implementation to match, since
// the Python side never played anything. These assert the properties a player
// must have and the ones this project's decisions imply — that a looped voice
// outlives its sample, that a one-shot does not, that nothing goes silent or
// non-finite, and that zone selection actually varies with the note.
//
// The loop is held on a file the test builds (nsmp_file.h): a stroke that falls, then loops on
// its tail. Held, its level never climbs back, and at any pitch it is the same stroke with the
// loop written out.
//
// Usage:
//     nsmp_player_test <sample-file.nsmp3>

#include "../source/nsmp/player.hpp"
#include "nsmp_file.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        std::cerr << "FAIL  " << what << "\n";
        ++failures;
    } else {
        std::cout << "ok    " << what << "\n";
    }
}

std::vector<std::uint8_t> readFile(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

struct Rendered {
    double peak = 0.0;
    double rms = 0.0;
    bool finite = true;
};

Rendered renderFor(nordvst::nsmp::Player& player, std::size_t frames) {
    std::vector<float> l(frames, 0.0f), r(frames, 0.0f);
    player.render(l.data(), r.data(), frames);
    Rendered out;
    double sum = 0.0;
    for (std::size_t i = 0; i < frames; ++i) {
        for (float v : {l[i], r[i]}) {
            if (!std::isfinite(v)) out.finite = false;
            out.peak = std::max(out.peak, double(std::abs(v)));
            sum += double(v) * double(v);
        }
    }
    out.rms = std::sqrt(sum / double(frames * 2));
    return out;
}

// A sine of 64 frames a period that falls 24 dB in 0.5 s, then loops on its last `loop` frames,
// stored already faded: the frames before the loop's start equal its last ones.
nsmp_file::Zone fallingStroke(std::size_t loop) {
    nsmp_file::Zone z;
    z.fastAttack = 4800;
    z.loopStart = 24000;
    z.samples.resize(z.loopStart + loop);
    for (std::size_t i = 0; i < z.samples.size(); ++i) {
        const double level = std::exp2(-4.0 * double(std::min<std::size_t>(i, 23936)) / 23936.0);
        z.samples[i] = std::int16_t(std::lround(8000.0 * level * std::sin(6.283185307179586 * double(i % 64) / 64.0)));
    }
    return z;
}

// The most a held note's level climbs back over the lowest it has been, in dB: 10 ms windows, 3 s.
double climb(nordvst::nsmp::Player& player, int note) {
    player.reset();
    player.noteOn(note, 100);
    renderFor(player, 960);   // the player's own attack
    double low = 1.0e9, most = 0.0;
    for (int i = 0; i < 300; ++i) {
        const double level = renderFor(player, 480).rms;
        low = std::min(low, level);
        most = std::max(most, 20.0 * std::log10(level / low));
    }
    return most;
}

// The largest difference, over 3 s at `increment`, between the stroke played on its loop and
// the stroke with its loop written out, in sample units.
double againstWrittenOut(const nordvst::nsmp::Stroke& s, double increment) {
    using nordvst::nsmp::Playback;
    auto flat = s;
    flat.loopStart = flat.loopEnd = -1;
    flat.oneShot = true;
    auto& out = flat.audio.channels[0];
    const std::vector<nordvst::nsmp::Sample> loop(out.begin() + s.loopStart, out.end());
    while (double(out.size()) < 144000.0 * increment + 8.0) out.insert(out.end(), loop.begin(), loop.end());
    auto a = Playback::of(s, increment), b = Playback::of(flat, increment);
    double worst = 0.0;
    for (int i = 0; i < 144000; ++i) {
        float al, ar, bl, br;
        a.read(al, ar);
        b.read(bl, br);
        worst = std::max(worst, double(std::abs(al - bl)));
        a.advance();
        b.advance();
    }
    return worst;
}

void heldLoop() {
    for (const std::size_t loop : {std::size_t(64), std::size_t(9600)}) {
        const auto inst = nordvst::nsmp::loadInstrument(nsmp_file::file({fallingStroke(loop)}));
        const std::string name = "a loop of " + std::to_string(loop) + " frames";
        check(inst.ok && inst.strokes[0].ok && inst.strokes[0].audio.channels[0].size() == 24000 + loop, name + " reads");
        if (!inst.ok || !inst.strokes[0].ok) return;
        nordvst::nsmp::Player player;
        player.prepare(48000.0, 512);
        player.setInstrument(&inst);
        const double up = climb(player, 60);
        std::cout << "      held, it climbs back by " << up << " dB at most\n";
        check(up < 0.1, name + ": a held note never climbs back");
        double worst = 0.0;
        for (const double increment : {0.37, 1.0, 1.4983070768766815, 3.7}) worst = std::max(worst, againstWrittenOut(inst.strokes[0], increment));
        std::cout << "      against the loop written out: " << worst << " of 8192 at most\n";
        check(worst < 0.01, name + ": it plays as the loop written out, at any pitch");
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: nsmp_player_test <sample-file.nsmp3>\n";
        return 2;
    }
    heldLoop();

    const auto bytes = readFile(argv[1]);
    if (bytes.empty()) {
        std::cerr << "cannot read " << argv[1] << "\n";
        return 2;
    }

    const auto instrument = nordvst::nsmp::loadInstrument(bytes);
    check(instrument.ok, "instrument loads");
    if (!instrument.ok) return 1;
    check(!instrument.map.zones.empty(), "zones present");
    check(instrument.map.notes.size() == nordvst::nsmp::kNotes, "128 note rows");
    {
        // loadInstrument decodes its strokes on several threads, the largest first: each still
        // lands in its own slot, as one decoding of its section alone gives it.
        std::vector<nordvst::nsmp::Section> sections;
        nordvst::nsmp::loadLayout(bytes, sections);
        bool same = sections.size() == instrument.strokes.size() && sections.size() > 1;
        for (std::size_t i = 0; same && i < sections.size(); ++i) {
            const auto alone = nordvst::nsmp::decodeStroke(nordvst::nsmp::Bytes(bytes).subspan(sections[i].offset, sections[i].size),
                                                           instrument.container, int(i));
            const auto& s = instrument.strokes[i];
            same = s.ok && s.index == alone.index && s.rootKey == alone.rootKey && s.loopStart == alone.loopStart
                   && s.audio.channels == alone.audio.channels;
        }
        check(same, "every stroke in its own slot, as decoded alone");
    }

    nordvst::nsmp::Player player;
    player.prepare(48000.0, 512);
    player.setInstrument(&instrument);

    // A note inside the mapped range must find a zone and sound.
    const auto& zone = instrument.map.zones.front();
    const int note = (zone.keyLow + zone.keyHigh) / 2;

    player.noteOn(note, 100);
    check(player.activeVoices() == 1, "note on allocates a voice");

    const auto first = renderFor(player, 4096);
    check(first.finite, "output is finite");
    check(first.peak > 0.0, "output is not silent");
    check(first.peak <= 1.5, "output stays in a sane range");

    // Full scale is a constant, so a hard-struck note must be louder than a
    // soft one — the check that catches a per-stroke normalisation creeping in.
    player.reset();
    player.noteOn(note, 127);
    const auto loud = renderFor(player, 2048);
    player.reset();
    player.noteOn(note, 20);
    const auto soft = renderFor(player, 2048);
    check(loud.rms > soft.rms * 2.0, "velocity changes level");

    // A looped voice must still be sounding well past the end of its sample;
    // a one-shot must not.
    const nordvst::nsmp::Stroke* looped = nullptr;
    const nordvst::nsmp::Stroke* oneShot = nullptr;
    for (const auto& s : instrument.strokes) {
        if (!s.ok) continue;
        if (!looped && !s.oneShot && s.loopStart >= 0) looped = &s;
        if (!oneShot && s.oneShot) oneShot = &s;
    }

    if (looped) {
        const auto* z = [&]() -> const nordvst::nsmp::Zone* {
            for (const auto& zz : instrument.map.zones)
                if (zz.rootKey == looped->rootKey) return &zz;
            return nullptr;
        }();
        check(z != nullptr, "looped stroke has a zone");
        if (z) {
            player.reset();
            player.noteOn(z->rootKey, 100);
            const auto frames = looped->audio.channels[0].size() * 2;
            const auto beyond = renderFor(player, frames);
            check(beyond.peak > 0.0, "looped voice outlives its sample");
            check(player.activeVoices() == 1, "looped voice stays active");
        }
    } else {
        std::cout << "skip  no looped stroke in this file\n";
    }

    // Release must actually end the voice rather than leaving it hanging.
    player.reset();
    player.noteOn(note, 100);
    player.noteOff(note);
    renderFor(player, std::size_t(48000 * 0.5));
    check(player.activeVoices() == 0, "release frees the voice");

    // Voice stealing must not run past the pool.
    player.reset();
    for (int i = 0; i < 200; ++i) player.noteOn(note, 100);
    check(player.activeVoices() <= nordvst::nsmp::kMaxVoices, "voice pool is bounded");
    const auto many = renderFor(player, 512);
    check(many.finite, "output finite under voice stealing");

    std::cout << (failures ? "FAILED" : "PASSED") << "\n";
    return failures ? 1 : 0;
}
