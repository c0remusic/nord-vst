// The Stage 4 ANALOG voice's pitch as the Wave 2 increment (wave2-port ticket 87,
// w2::Pitch::voiceIncrement in source/synth/w2_pitch.h), held to w2::Pitch, the port the goldens
// hold (test w2_pitch):
// - every note of the oscillator goldens (docs/research/data/wave2/osc.json, the note numbers
//   only) and every MIDI note, with no offset: Pitch's increment after its key on, to the bit;
// - a tune, a tune with the third envelope's pitch modulation, and the clip at both ends: the
//   offset Pitch's own sum carries off the key, in semitones, gives Pitch's increment;
// - an octave of offset is the note an octave up.
// Two negative controls must differ: the key term without the default program's offset, and the
// clip at the cutoff block's bound.

#include "synth/w2_pitch.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <tuple>

namespace w2 = nordvst::synth::w2;

namespace {

int failures = 0;

void check(bool ok, const char* what, int note, double semitones) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s: note %d, %+.9f semitones\n", what, note, semitones);
}

bool same(float a, float b) { return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b); }

// Pitch after its key on at `note`, with `tune` and `depth` words, `passes` passes of a constant
// third envelope output `env`.
w2::Pitch run(int note, std::uint32_t tune, std::uint32_t depth, float env, int passes) {
    w2::Pitch p;
    p.set(tune, depth);
    p.noteOn(note);
    for (int i = 0; i < passes; ++i) p.step(env);
    return p;
}

// The offset Pitch's sum carries off the key, in semitones (exact: an int32 over 2^24).
double offsetOf(const w2::Pitch& p, int note) {
    return (double(p.sum()) - double(w2::Pitch::keyTerm(note))) * 0x1p-24;
}

std::set<int> goldenNotes() {
    std::ifstream in(W2_OSC_DATA "osc.json");
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string s = ss.str();
    std::set<int> notes;
    for (std::size_t at = s.find("\"note\": "); at != std::string::npos; at = s.find("\"note\": ", at + 1))
        notes.insert(std::stoi(s.substr(at + 8)));
    return notes;
}

}  // namespace

int main() {
    const std::set<int> golden = goldenNotes();
    std::printf("osc.json notes:");
    for (int n : golden) std::printf(" %d", n);
    std::printf("\n");
    if (golden.size() != 9) ++failures, std::printf("FAIL osc.json: %zu notes, 9 expected\n", golden.size());

    // No offset: the golden notes, then every MIDI note.
    int keyControl = 0;
    for (int n = 0; n < 128; ++n) {
        const float want = run(n, 0, 0, 0.0f, 1).increment();
        check(same(w2::Pitch::voiceIncrement(n, 0.0), want), golden.count(n) ? "osc.json note" : "note", n, 0.0);
        // negative control: the key term without kKeyOffset
        keyControl += !same(w2::Pitch::incrementOf(std::int32_t(std::uint32_t(n - 60) << 24)), want);
    }
    std::printf("no offset: 128 notes compared; control without the key offset differs on %d\n", keyControl);
    if (keyControl == 0) ++failures, std::printf("FAIL control: the key offset changes nothing\n");

    // A tune, with and without the third envelope's modulation (the smoothing settled), on the
    // golden notes.
    struct Mod {
        std::uint32_t tune, depth;
        float env;
    };
    const Mod mods[] = {{0x00800000u, 0, 0.0f},          {0xFF000000u, 0, 0.0f},         {0x0123ABCDu, 0, 0.0f},
                        {0xF3A1B2C4u, 0, 0.0f},          {0x0C000000u, 0, 0.0f},         {0x00800000u, 0x30000000u, 0.5f},
                        {0xFE000000u, 0x30000000u, 0.73f}};
    int modCount = 0;
    for (const Mod& m : mods)
        for (int n : golden) {
            const w2::Pitch p = run(n, m.tune, m.depth, m.env, 4000);
            const double off = offsetOf(p, n);
            check(off != 0.0, "offset reached the sum", n, off);
            check(same(w2::Pitch::voiceIncrement(n, off), p.increment()), "tune/modulation", n, off);
            ++modCount;
        }
    std::printf("tune and modulation: %d cases compared\n", modCount);
    if (modCount != 63) ++failures, std::printf("FAIL tune and modulation: %d cases, 63 expected\n", modCount);

    // The clip at both ends: +-64 semitones of tune 40 semitones off note 60 pass the +-88 bound.
    int clipControl = 0;
    for (const auto& [note, tune, bound] : {std::tuple{100, 0x40000000u, w2::Pitch::kClip},
                                            std::tuple{20, 0xC0000000u, -w2::Pitch::kClip}}) {
        const w2::Pitch p = run(note, tune, 0, 0.0f, 4000);
        const double off = double(std::int32_t(tune)) * 0x1p-24;
        check(p.sum() == bound, "Pitch at the clip", note, off);
        check(same(w2::Pitch::voiceIncrement(note, off), p.increment()), "clip", note, off);
        const double further = off + (bound > 0 ? 20.0 : -20.0);
        check(same(w2::Pitch::voiceIncrement(note, further), p.increment()), "clip, further", note, further);
        // negative control: the cutoff block's bound
        clipControl += !same(w2::Pitch::incrementOf(bound > 0 ? w2::Cutoff::kClip : -w2::Cutoff::kClip),
                             p.increment());
    }
    std::printf("clip: both ends compared; control at the cutoff's bound differs on %d of 2\n", clipControl);
    if (clipControl != 2) ++failures, std::printf("FAIL control: the clip bound changes nothing\n");

    // An octave of offset (OCTAVE SHIFT) is the note an octave up.
    for (int n = 0; n + 12 < 128; ++n)
        check(same(w2::Pitch::voiceIncrement(n, 12.0), w2::Pitch::voiceIncrement(n + 12, 0.0)), "octave", n, 12.0);

    std::printf(failures == 0 ? "PASS\n" : "%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
