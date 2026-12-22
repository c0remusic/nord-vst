#pragma once
// What the SYNTH display shows: the page of the cap that has its three dials (RackGesture.h
// litCap), drawn on the Stage 4's 128 x 64 dots (Oled.h). Framework-free; the mock-ups the user
// approved on 2026-12-15 are its reference.
//
// After the manual's drawings (v1.6X): OSC WAVEFORM and SAMPLE LIBRARY p. 27-28, the wave's picture
// p. 29-30, FILTER p. 31, the envelopes p. 33 (its diagram), ARPEGGIATOR p. 35, VIBRATO p. 37. The manual draws
// no display for PITCH, the LFO's WAVEFORM, the PATTERN strip or the Wave 2 pages: those are the
// plugin's own, in the same manner.

#include "Oled.h"
#include "PanelBridge.h"
#include "RackGesture.h"
#include "../synth/analog_section.h"
#include "../synth/arp_patterns.h"
#include "../synth/env_times.h"
#include "../synth/oscillator.h"

#include <cstdio>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace nordvst::oled {

struct SynthView {
    rack::Values value;
    panel::Focus focus{"synth"};
    bool sounds = true;              // the section runs (a host below 44.1 kHz leaves it silent)
    const char* waveError = nullptr; // why the WAVE tables are not there
    const synth::w2::WaveTableImage* w2Tables = nullptr;   // W2 WAVE TABLE's, for their names
    const synth::w2::FmBank* w2Fm = nullptr;               // W2 FM's words: whether they sound, each wave's routine
    // the focused layer's sample: its name, its Nord category, its place there (from 1) and how
    // many the category has; place 0 when no file of the library is loaded
    std::string sample, group;
    std::string version, size;       // said in the category's place when they are not empty (INFO, manual p. 28)
    int place = 0, count = 0;
    bool keepEdits = false;          // the sample that just came left the layer's settings: SAMPLE LIBRARY says it
};

namespace synth_screen {

namespace sy = nordvst::synth;

inline constexpr std::array<int, 3> kDialX{20, 62, 105};   // the three dials' columns

using Shape = std::vector<std::pair<float, float>>;   // points in 0..1, y up

[[nodiscard]] inline Shape sine() {
    Shape s;
    for (int i = 0; i <= 24; ++i) s.emplace_back(float(i) / 24.0f, 0.5f + 0.5f * std::sin(float(i) / 12.0f * std::numbers::pi_v<float>));
    return s;
}
[[nodiscard]] inline Shape pulse(float width) { return {{0.0f, 0.0f}, {0.0f, 1.0f}, {width, 1.0f}, {width, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}}; }
inline const Shape kTriangle{{0.0f, 0.0f}, {0.5f, 1.0f}, {1.0f, 0.0f}}, kSaw{{0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 0.0f}},
    kInvertedSaw{{0.0f, 0.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}};

inline void draw(Oled& o, const Shape& s, int x, int y, int w, int h) {
    const auto at = [&](const std::pair<float, float>& p) {
        return std::pair{x + int(std::lround(p.first * float(w))), y + h - int(std::lround(p.second * float(h)))};
    };
    for (std::size_t i = 1; i < s.size(); ++i) {
        const auto a = at(s[i - 1]), b = at(s[i]);
        o.segment(a.first, a.second, b.first, b.second);
    }
}

/** A wave's picture, as the manual's tables draw it (OSC CTRL at 0); nothing for a wave they have none for. */
inline void drawWave(Oled& o, const sy::PlayableWave& wave) {
    constexpr int x = 92, y = 25, w = 30, h = 16;
    const std::string_view name = wave.name;
    const auto is = [&](std::string_view start) { return name.starts_with(start); };
    constexpr int kMulti = 5, kSuper = 6, kShapeSine = 4;
    if (wave.firmwareCat == kMulti || wave.firmwareCat == kSuper || is("Sub ")) {   // two oscillators, one over the other
        if (name == "Organ") return;
        const bool square = is("Square");
        for (int i = 0; i < 3; ++i) draw(o, square ? pulse(0.5f) : kSaw, 84 + i * 14, 24, 13, 8);
        draw(o, square || is("Sub ") ? pulse(0.5f) : kSaw, 84, 34, 41, 8);
        return;
    }
    if (wave.firmwareCat == kShapeSine || name == "Sine") return draw(o, sine(), x, y, w, h);
    if (name == "Triangle") return draw(o, kTriangle, x, y, w, h);
    if (name == "Saw") return draw(o, kSaw, x, y, w, h);
    if (name == "Square") return draw(o, pulse(0.5f), x, y, w, h);
    if (name == "Pulse 33") return draw(o, pulse(0.33f), x, y, w, h);
    if (name == "Pulse 10") return draw(o, pulse(0.1f), x, y, w, h);
    if (name == "Chop Saw 1") return draw(o, {{0.0f, 0.0f}, {0.25f, 0.0f}, {0.25f, 1.0f}, {0.75f, 0.5f}, {0.75f, 0.0f}, {1.0f, 0.0f}}, x, y, w, h);
    if (name == "Chop Saw 2")
        return draw(o, {{0.0f, 0.0f}, {0.08f, 0.0f}, {0.08f, 1.0f}, {0.35f, 0.7f}, {0.35f, 0.0f}, {0.58f, 0.0f}, {0.58f, 0.5f}, {0.85f, 0.2f}, {0.85f, 0.0f}, {1.0f, 0.0f}}, x, y, w, h);
    if (name == "Chop Square") return draw(o, {{0.0f, 0.0f}, {0.0f, 1.0f}, {0.25f, 1.0f}, {0.25f, 0.0f}, {1.0f, 0.0f}}, x, y, w, h);
    if (name == "Half Sine" || name == "Parabolic") {
        const bool half = name == "Half Sine";
        Shape s;
        for (int i = 0; i <= 24; ++i) {
            const float t = float(i) / 24.0f;
            s.emplace_back(t, half ? std::max(0.0f, std::sin(t * 2.0f * std::numbers::pi_v<float>))
                                   : 1.0f - std::sqrt(std::abs(2.0f * t - 1.0f)));
        }
        return draw(o, s, x, y, w, h);
    }
    if (name.ends_with("Noise"))   // any run of bars reads as noise; this one is a fixed word's bits
        for (std::uint32_t i = 0, r = 0x2A6D365Au; i <= std::uint32_t(w); ++i, r = r * 1664525u + 1013904223u)
            o.segment(x + int(i), y + h / 2 - int(r >> 29), x + int(i), y + h / 2 + int(r >> 26 & 7u));
}

/** A W2 FM wave's operators where a wave's picture goes (w2_osc.h stepFm): A into B and C into D
    for Fm, A into B into D for FmChain; one row centred on the display, boxes of 9 x 11 dots, an
    arrow between two boxes 16 apart, a clear dot around each letter. The routine is the one the
    wave's words run (fm_words.bin), not one read from its letter: which object is which letter is
    VERIFIED (w2_bank1.h). The ratio is WAVE's value under it, said once (the user, 2026-12-21). */
inline constexpr int kFmTop = 28, kFmBoxW = 9, kFmBoxH = 11, kFmLetterY = kFmTop + 2;
inline constexpr std::array<int, 4> kFmPairsX{35, 51, 68, 84};   // A, B, C, D
inline constexpr std::array<int, 3> kFmChainX{44, 60, 76};       // A, B, D
inline void drawFm(Oled& o, sy::w2::Oscillator::Routine routine) {
    const bool chain = routine == sy::w2::Oscillator::Routine::FmChain;
    const std::span<const int> xs = chain ? std::span<const int>(kFmChainX) : std::span<const int>(kFmPairsX);
    const std::string_view ops = chain ? "ABD" : "ABCD";
    constexpr int mid = kFmTop + kFmBoxH / 2;
    for (std::size_t i = 0; i < xs.size(); ++i) {
        const int x = xs[i];
        if (i > 0 && x - xs[i - 1] == 16) {   // the arrow from the box before
            o.segment(x - 7, mid, x - 3, mid);
            o.arrow(x - 2, mid, 1, 0);
        }
        o.frame({x, kFmTop, x + kFmBoxW - 1, kFmTop + kFmBoxH - 1});
        o.text(x + kFmBoxW / 2, kFmLetterY, ops.substr(i, 1), true, Align::centre);
    }
}

/** A filter type's curve over the axes in the display's left third; fixed per type: FREQ and RES do not move it. */
inline void drawFilter(Oled& o, int type) {
    constexpr int x = 2, y = 33, w = 36, h = 19;
    o.line({{x, 24}, {x, y + h}, {x + w + 2, y + h}});
    const auto lowpass = [&](float knee, float fall) {   // flat to the knee, then a parabola to the floor
        int last = y;
        for (int i = 1; i <= w; ++i) {
            const float t = std::max(0.0f, (float(i) / float(w) - knee) / fall);
            if (t > 1.0f) break;
            const int now = y + int(std::lround(float(h) * t * t));
            o.segment(x + i - 1, last, x + i, now);
            last = now;
        }
    };
    switch (type) {   // the list's order: LP 12, LP 24, LP M, LP+HP, BP, HP
    case 0: return lowpass(0.4f, 0.6f);
    case 1: return lowpass(0.4f, 0.36f);
    case 2: return lowpass(0.5f, 0.38f);
    case 3:
        draw(o, {{0.0f, 1.0f}, {0.12f, 1.0f}, {0.27f, 0.79f}, {0.42f, 0.0f}}, x, y, w, h);
        return draw(o, {{0.58f, 0.0f}, {0.73f, 0.79f}, {0.88f, 1.0f}, {1.0f, 1.0f}}, x, y, w, h);
    case 4: return draw(o, {{0.15f, 0.0f}, {0.35f, 0.79f}, {0.5f, 1.0f}, {0.65f, 0.79f}, {0.85f, 0.0f}}, x, y, w, h);
    default: return draw(o, {{0.2f, 0.0f}, {0.4f, 0.79f}, {0.55f, 1.0f}, {1.0f, 1.0f}}, x, y, w, h);
    }
}

/** An envelope from its three dials' levels, under the times the Stage 4 prints for them
    (env_times.h), as one line: the rise, the fall of a held note (a plateau when DECAY never
    falls), a dotted line where the key goes up, and the release from the level it has
    there. The manual's display draws the release from full level again (p. 33); the user read that as the
    sound rising, and chose the manual's diagram of the same page instead (2026-12-16). A drawing, not a
    measure: the key goes up higher for a longer DECAY, or at `sustain` (0..1, below 0 for none), and
    4 dots over the floor at least, for RELEASE to be read. */
inline void drawEnvelope(Oled& o, float attack, float decay, float release, float sustain = -1.0f) {
    constexpr int left = 2, right = 125, top = 31, floor = 52, up = 88;   // `up`: the key's
    constexpr float full = float(floor - top), least = 4.0f;
    const int peak = left + 2 + int(std::lround(attack * 32.0f));
    const auto knob = [](float level) { return int(std::lround(level * 127.0f)); };
    const bool held = knob(decay) == 127;
    o.text(kDialX[0], 21, sy::attackTime(knob(attack)), true, Align::centre);
    o.text(kDialX[1], 21, sy::decayTime(knob(decay)), true, Align::centre);
    o.text(kDialX[2], 21, sy::releaseTime(knob(release)), true, Align::centre);
    // from x0 to x1, `from` dots over the floor towards `to`, by a factor e every `width` dots; the row it ends on
    const auto fall = [&](int x0, int x1, float from, float to, float width) {
        int last = floor - int(std::lround(from));
        for (int x = x0 + 1; x <= x1; ++x) {
            const int now = floor - int(std::lround(to + (from - to) * std::exp(-float(x - x0) / width)));
            o.segment(x - 1, last, x, now);
            last = now;
        }
        return last;
    };
    o.segment(left, floor, peak, top);
    const float span = float(up - peak);
    int keyUp = top;
    if (held) o.segment(peak, top, up, top);
    else if (sustain >= 0.0f)   // there before the key goes up
        keyUp = fall(peak, up, full, std::max(least, full * sustain), (3.0f + decay * (span - 3.0f)) / 4.2f);
    else   // still falling there: the 0.5 gives the approved picture's level at 475 ms, the 1.5 about 20 dots at 19 ms
        keyUp = fall(peak, up, full, least, 0.7f + 0.5f * span * std::pow(decay / (1.0f - decay), 1.5f));
    for (int y = keyUp; y <= floor; y += 2) o.dot(up, y);
    fall(up, right, float(floor - keyUp), 0.0f, (3.0f + release * 33.0f) / 4.2f);
}

/** A dial's name under the display, and what stands over its value when the name alone does not say. */
struct DialName {
    const char* param;
    const char* key;
    const char* over = nullptr;
};
inline constexpr DialName kDialNames[] = {
    {"synth.filter.type", "TYPE"}, {"synth.filter.kbd", "KBD TRK"}, {"synth.filter.drive", "DRIVE"},
    {"synth.osc.tune.coarse", "PITCH"}, {"synth.osc.tune.fine", "FINE"},
    {"synth.vibrato.rate", "RATE"}, {"synth.vibrato.amount", "AMOUNT"}, {"synth.vibrato.delay", "DELAY"},
    {"synth.ampenv.sustain", "SUSTAIN"}, {"synth.ampenv.transient", "TRANS"}, {"synth.skipatk", "SKIP"},
    {"synth.fenv.sustain", "SUSTAIN"}, {"synth.fenv.inv", "INV"}, {"synth.filter.freq.wheel", "WHEEL", "Freq"},
    {"synth.osc.dual", "DUAL"}, {"synth.osc.env.mode", "MODE"}, {"synth.osc.ctrl.wheel", "WHEEL", "Osc Ctrl"},
    {"synth.lfo.amount.wheel", "WHEEL", "LFO Amt"},
    {"synth.smpflt.on", "FILTER"}, {"synth.smpflt.type", "TYPE"}, {"synth.smpflt.freq", "FREQ"},
    {"synth.smpflt.kbd", "KBD TRK"}, {"synth.smpflt.vel", "VEL"}, {"synth.pan", "PAN"},
};

/** The wave as the Stage 4 names it, its category first when the wave's own name is not enough
    ("Pure Saw", "Multi Saw 8ve"; "Pink Noise", "Tines", "Harmonic B"); a Wave 2 table by its record's
    name in `w2Tables`. */
[[nodiscard]] inline std::string waveName(int wave, const sy::w2::WaveTableImage* w2Tables = nullptr) {
    const auto names = sy::waveNames(wave);
    std::string category = names.category;
    if (sy::typeOf(wave) == sy::kTypeFm) return category;
    if (wave >= sy::kFirstW2Fm) return "W2 " + category;   // as the FM type's: "W2 B Harmonic"
    if (wave >= sy::kFirstW2Table && w2Tables != nullptr && w2Tables->available())
        return "W2 " + w2Tables->tables[std::size_t(wave - sy::kFirstW2Table)].name;
    if (sy::typeOf(wave) == sy::kTypeW2) return "W2 " + names.wave;
    if (sy::typeOf(wave) == sy::kTypeWave || category == "MISC" || category == "SUB OSC") return names.wave;
    for (std::size_t i = 1; i < category.size(); ++i)
        if (category[i - 1] != ' ') category[i] = char(std::tolower(category[i]));
    return category + " " + names.wave;
}

/** The wave WAVEFORM SELECT has on the focused layer (oscillator.h selectedWave). */
[[nodiscard]] inline int selectedWave(const rack::Values& value, const panel::Focus& focus) {
    const auto option = [&](const char* id) { return int(value(panel::focusedId(id, focus)) + 0.5f); };
    return sy::selectedWave(option("synth.osc.type"), option("synth.osc.cat"), option("synth.osc.wave"));
}

/** Draws one SynthView's page. */
class Page {
public:
    explicit Page(const SynthView& v) : v_(v), cap_(v.keepEdits ? "synth.waveform" : rack::litCap(v.value)) {}

    [[nodiscard]] Oled drawn() {
        if (!v_.sounds) return silent();
        if (cap_ == "synth.waveform") v_.keepEdits || rack::samplePage(v_.value, v_.focus) ? sample() : waveform();
        else if (cap_ == "synth.arp.menu") arpeggiator();
        else if (cap_ == "synth.arp.menu2") pattern();
        else if (cap_ == "synth.lfo.menu") lfo();
        else if (cap_.empty() || cap_ == "synth.fenv" || cap_ == "synth.osc.env") envelope();
        else dials();
        return o_;
    }

private:
    const SynthView& v_;
    const std::string cap_;
    Oled o_;

    /** The focused layer's value of `id`, and a list's option. */
    [[nodiscard]] float level(std::string_view id) const { return v_.value(panel::focusedId(id, v_.focus)); }
    [[nodiscard]] int option(std::string_view id) const { return int(level(id) + 0.5f); }
    [[nodiscard]] char layer() const { return char(v_.focus.synth.empty() ? 'A' : std::toupper(v_.focus.synth[0])); }
    [[nodiscard]] int wave() const { return selectedWave(v_.value, v_.focus); }
    [[nodiscard]] static std::string count(int place, int of) { return std::to_string(place) + "(" + std::to_string(of) + ")"; }

    /** What the focused layer plays, at the top of every page but the two that choose it. */
    [[nodiscard]] std::string sound() const {
        if (rack::synthAnalog(v_.value, v_.focus)) return waveName(wave(), v_.w2Tables);
        return v_.sample.empty() ? "No sample" : shown(v_.sample);
    }
    void layerMark(int y) {
        o_.fill({0, y, 8, y + 8});
        o_.text(2, y + 1, std::string(1, layer()), false);
    }
    void soundLine() {
        layerMark(0);
        o_.text(12, 1, Oled::fitted(sound(), kWidth - 12));
    }
    void head(std::string_view title) {
        soundLine();
        o_.title(10, title, pageCount());
    }
    /** "1/2": this page among the cap's (kDialPages), when a second press turns it. */
    [[nodiscard]] std::string pageCount() const {
        const std::string here = cap_.empty() ? "none" : cap_, first = rack::pageHead(cap_);
        int page = 0, pages = 0;
        for (const auto& p : panel::kDialPages) {
            if (first != p.head) continue;
            ++pages;
            if (here == p.page) page = pages;
        }
        return pages > 1 ? std::to_string(page) + "/" + std::to_string(pages) : "";
    }

    [[nodiscard]] Oled silent() {
        o_.title(0, "SYNTH");
        o_.name(0, 18, "Silent", kWidth);
        o_.text(0, 36, "Host rate under");
        o_.text(0, 46, "44.1 kHz");
        return o_;
    }

    void waveform() {
        const int w = wave();
        const auto names = sy::waveNames(w);
        o_.title(0, "OSC WAVEFORM", pageCount());
        layerMark(11);
        o_.name(12, 12, waveName(w, v_.w2Tables), kWidth - 12);
        const bool fm = w >= sy::kFirstW2Fm;
        const bool noW2 = !fm && w >= sy::kFirstW2Table && (v_.w2Tables == nullptr || !v_.w2Tables->available());
        const bool noFm = fm && (v_.w2Fm == nullptr || !v_.w2Fm->available());
        const char* unavailable = noW2 ? "no Wave 2 v1.24 OS" : noFm ? "no fm_words.bin" : sy::readsWaveBank(w) ? v_.waveError : nullptr;
        std::string category = names.category, place;
        if (category == "SHAPE SINE") category = "SHP SINE";         // the column's width
        if (category == "BELLS/TINES") category = "BELLS";
        if (category == "WAVE TABLE") category = "TABLE";
        // FM's and W2 FM's (laid as FM's from `first`): CAT by its place in the list, WAVE by its partial or semitones
        const auto fmPlace = [&](int first) {
            category = count(sy::fmObject(sy::fmWave(w - first)) + 1, sy::kFmCategories);
            place = names.wave;
            if (const std::string_view partial = "partial "; place.starts_with(partial)) place.erase(0, partial.size());
        };
        switch (sy::typeOf(w)) {
        case sy::kTypeAnalog: {
            const auto& c = sy::categoryOf(w);
            place = count(w - c.first + 1, c.count);
            if (unavailable == nullptr) drawWave(o_, sy::kWaves[w]);
            break;
        }
        case sy::kTypeWave: {
            const auto& c = sy::wave_bank::kCategories[sy::wave_bank::kWaves[w - sy::kWaveCount].category];
            place = count(w - sy::kWaveCount - c.first + 1, c.count);
            break;
        }
        case sy::kTypeFm:
            fmPlace(sy::kFirstFm);
            break;
        default:
            if (fm) {
                fmPlace(sy::kFirstW2Fm);
                if (unavailable == nullptr) drawFm(o_, v_.w2Fm->waves[std::size_t(sy::w2FmWave(w))].routine);
            } else {
                place = w < sy::kFirstW2Table ? count(w - sy::kFirstW2 + 1, sy::kW2AnalogWaves)
                                              : count(w - sy::kFirstW2Table + 1, sy::w2::kWaveTables);
            }
        }
        if (unavailable != nullptr) {
            o_.frame({0, 25, kWidth - 1, 43});
            o_.text(kWidth / 2, 26, "Unavailable", true, Align::centre);
            o_.text(kWidth / 2, 35, unavailable, true, Align::centre);
        }
        o_.text(kDialX[0], 46, names.type, true, Align::centre);
        o_.text(kDialX[1], 46, category, true, Align::centre);
        o_.text(kDialX[2], 46, place, true, Align::centre);
        o_.key(kDialX[0], "TYPE");
        o_.key(kDialX[1], "CAT");
        o_.key(kDialX[2], "WAVE");
    }

    void sample() {
        o_.title(0, "SAMPLE LIBRARY", pageCount());
        layerMark(11);
        o_.name(12, 12, sound(), kWidth - 12);
        const auto line = v_.size.empty() ? v_.group : "Version " + v_.version + "  " + v_.size;
        if (!line.empty()) {
            const auto group = Oled::fitted(plain(line), kWidth - 16);
            o_.fill({11, 26, 11 + Oled::width(group) + 3, 34});
            o_.text(13, 27, group, false);
        }
        if (v_.keepEdits) {   // the Stage 4's words (manual p. 28); their place is the plugin's own
            o_.key(kDialX[1], "KEEP EDITS");
            return;
        }
        if (v_.count > 0) o_.text(kDialX[2], 46, v_.place > 0 ? count(v_.place, v_.count) : "-(" + std::to_string(v_.count) + ")", true, Align::centre);
        o_.key(kDialX[1], "CAT");
        o_.key(kDialX[2], "SAMPLE");
    }

    void envelope() {
        head(cap_.empty() ? "AMP ENVELOPE" : cap_ == "synth.fenv" ? "FILTER ENVELOPE" : "OSC ENVELOPE");
        std::array<float, 3> at{};
        for (int d = 0; d < 3; ++d) at[std::size_t(d)] = level(rack::dialParam(d, cap_));
        // SUSTAIN, on the second page of the two that have one: OFF, then 0..127
        const int sustain = cap_ == "synth.osc.env" ? 0 : option(cap_.empty() ? "synth.ampenv.sustain" : "synth.fenv.sustain");
        drawEnvelope(o_, at[0], at[1], at[2], float(sustain - 1) / 127.0f);
        o_.key(kDialX[0], "ATTACK");
        o_.key(kDialX[1], "DECAY");
        o_.key(kDialX[2], "RELEASE");
    }

    void lfo() {
        head("LFO WAVEFORM");
        static constexpr const char* kNames[] = {"Triangle", "Saw", "Inv Saw", "Square", "S/H"};   // synth.lfo.wave's order
        static_assert(std::size(kNames) == std::size(panel::ksynth_lfo_wave_options));
        const int set = option("synth.lfo.wave"), n = int(std::size(kNames));
        const Shape shapes[] = {kTriangle, kSaw, kInvertedSaw, pulse(0.5f)};
        for (int i = 0; i < 4; ++i) draw(o_, shapes[i], 4 + i * 25, 25, 16, 10);
        o_.text(107, 27, "S/H");
        o_.frame({1 + set * 25, 21, 1 + set * 25 + 22, 39});
        o_.text(2, 45, kNames[std::clamp(set, 0, n - 1)]);
        o_.text(kWidth - 2, 45, count(set + 1, n), true, Align::right);
        o_.key(kDialX[0], "WAVE");
    }

    /** "1 2" over the left dial, the arpeggiator's page inverted (manual p. 35). */
    void arpPages(int set) {
        for (int i = 1; i <= 2; ++i) {
            const int x = i * 10 - 7;
            if (i == set) o_.fill({x - 2, Oled::kKeyTop, x + 6, Oled::kKeyTop + 8});
            o_.text(x, Oled::kKeyTop + 1, std::to_string(i), i != set);
        }
    }
    void arpeggiator() {
        soundLine();
        o_.title(10, "ARPEGGIATOR");
        o_.options(54, optionsOf("synth.arp.dir"), option("synth.arp.dir"), 20, 8);
        o_.options(kDialX[2], {"OFF", "ON"}, option("synth.arp.zigzag"), 20, 8);
        arpPages(1);
        o_.key(53, "DIRECTION");
        o_.key(kDialX[2] + 3, "ZIGZAG");
    }
    void pattern() {
        soundLine();
        o_.title(10, "PATTERN");
        const int set = std::clamp(option("synth.arp.pattern"), 0, sy::kArpPatterns - 1);
        const auto& p = sy::kArpPattern[set];
        o_.text(2, 22, p.name);
        o_.text(kWidth - 2, 22, count(set, sy::kArpPatterns - 1), true, Align::right);
        // the notes over the pattern's slots (half a step each): type 0 / 1 a note on, 2 held, 3 off
        o_.frame({0, 32, kWidth - 1, 51});
        const auto x = [&](int slot) { return 2 + slot * 124 / p.slots; };
        bool on = false;
        for (int i = 0; i < p.slots; ++i) {
            const int type = p.record[i][0];
            on = type < 2 || (on && type == 2);
            if (on) o_.fill({x(i), 39, x(i + 1) - 1, 44});
            else if (type == 3) o_.fill({x(i), 39, x(i) + 1, 44});
            if (i > 0 && i % 8 == 0)   // a beat of four steps
                for (const int y : {33, 34, 49, 50}) o_.dot(x(i), y);
        }
        arpPages(2);
        o_.key(kDialX[2], "PRESET");
    }

    [[nodiscard]] std::vector<std::string> optionsOf(std::string_view id) const {
        // the two lists the Stage 4 writes otherwise than the parameter (manual p. 31)
        if (id == "synth.filter.kbd") return {"OFF", "1/3", "2/3", "3/3"};
        if (id == "synth.filter.drive") return {"OFF", "1", "2", "3"};
        const auto* p = panel::parameter(panel::focusedId(id, v_.focus));
        if (p == nullptr || p->kind == panel::ParamKind::toggle) return {"OFF", "ON"};
        std::vector<std::string> all(p->options, p->options + p->optionCount);
        if (id == "synth.vibrato.delay")   // "0.7 S", the parameters' names being upper case
            for (auto& s : all) s.back() = 's';
        return all;
    }
    /** A level as its dial reads it: the vibrato's units, or the panel's 0..127. */
    [[nodiscard]] static std::string value(std::string_view id, float v) {
        char t[16];
        const int knob = int(std::lround(v * 127.0f));
        if (id == "synth.vibrato.rate") std::snprintf(t, sizeof t, "%.1f Hz", sy::AnalogSection::vibratoHz(knob));
        else if (id == "synth.vibrato.amount")   // its 0..50 is the display's 0..10
            std::snprintf(t, sizeof t, "%.1f", double(std::lround(v * float(sy::AnalogSection::kVibratoAmountMax))) / 5.0);
        else if (id == "synth.pan" && knob == 64) return "C";   // L64 .. C .. R63
        else if (id == "synth.pan") std::snprintf(t, sizeof t, "%c%d", knob < 64 ? 'L' : 'R', std::abs(knob - 64));
        else std::snprintf(t, sizeof t, "%d", knob);
        return t;
    }

    /** A page whose three dials show as knobs and option columns: FILTER, PITCH, VIBRATO, the Wave 2's. */
    void dials() {
        head(cap_ == "synth.filter.edit"    ? "FILTER"
             : cap_ == "synth.pitch"        ? "OSC PITCH"
             : cap_ == "synth.vib.menu" ? "VIBRATO"
             : cap_ == "synth.panning.menu" ? "PAN"
             : cap_ == "synth.w2.amp"       ? "AMP ENVELOPE"
             : cap_ == "synth.w2.fenv"      ? "FILTER ENVELOPE"
             : cap_ == "synth.w2.osc"       ? "OSCILLATOR"
             : cap_ == "synth.w2.oscenv"    ? "OSC ENVELOPE"
                                            : "SMP FILTER");
        for (int d = 0; d < 3; ++d)
            if (const auto id = rack::dialParam(d, cap_); !id.empty()) dial(kDialX[std::size_t(d)], id);
    }
    void dial(int x, const std::string& id) {
        const auto* name = std::find_if(std::begin(kDialNames), std::end(kDialNames), [&](const DialName& n) { return id == n.param; });
        const auto* p = panel::parameter(panel::focusedId(id, v_.focus));
        if (name == std::end(kDialNames) || p == nullptr) return;
        o_.key(x, name->key);
        // DUAL acts on W2 ANALOG's saw only (wave2-port ticket 89): elsewhere a dash
        if (id == "synth.osc.dual" && !(rack::synthAnalog(v_.value, v_.focus) && wave() == sy::kW2Saw))
            return o_.segment(x - 4, 30, x + 4, 30);
        if (p->kind == panel::ParamKind::level) return o_.knob(x, level(id), value(id, level(id)));
        const auto all = optionsOf(id);
        const int set = std::clamp(option(id), 0, int(all.size()) - 1);
        if (id == "synth.filter.type") {
            o_.text(6, 21, all[std::size_t(set)]);
            return drawFilter(o_, set);
        }
        if (id.starts_with("synth.osc.tune.") || int(all.size()) > kMostListed) {   // a long list turns as a knob does
            const char* unit = id == "synth.osc.tune.coarse" ? " st" : id == "synth.osc.tune.fine" ? " ct" : "";
            return o_.knob(x, float(set) / float(all.size() - 1), all[std::size_t(set)] + unit);
        }
        constexpr int rows = 4;   // past four, the list scrolls under the option set
        const int first = std::clamp(set - 2, 0, std::max(0, int(all.size()) - rows));
        std::vector<std::string> shown(all.begin() + first, all.begin() + std::min(int(all.size()), first + rows));
        if (name->over != nullptr) o_.text(x, 21, name->over, true, Align::centre);
        const bool full = int(shown.size()) == rows;
        o_.options(x, shown, set - first, name->over != nullptr ? 32 : full ? 20 : 24, full ? 8 : 9);
    }
    static constexpr int kMostListed = 30;   // VIBRATO's delays; a SUSTAIN has 129
};

}  // namespace synth_screen

[[nodiscard]] inline Oled synthScreen(const SynthView& view) { return synth_screen::Page(view).drawn(); }

}  // namespace nordvst::oled
