// The rack's two displays (source/plugin/Oled.h, SynthScreen.h, MenuScreen.h), drawn headless.
//
// Every page of the SYNTH display, with each of its parameters at every option (a level at 0, 1/2
// and 1), and every wave of the oscillator: nothing drawn past the edges, no text on another's ink.
// Each dial moves its page's picture: a setting the display does not follow fails here. The MENU's
// views likewise, their parts inside the boxes a click hits.
//
//   oled_screen_test [sheet.pgm]     also writes a sheet of the pages, 128 x 64 dots each

#include "../source/plugin/KnobTexts.h"
#include "../source/plugin/MenuPages.h"
#include "../source/plugin/MenuScreen.h"
#include "../source/plugin/SynthScreen.h"

#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <tuple>

namespace {

namespace ol = nordvst::oled;
namespace r = nordvst::rack;
namespace p = nordvst::panel;

int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}

struct State {
    std::map<std::string, float> raw;
    State() {
        for (const auto& spec : p::kParameters) raw[spec.id] = spec.defaultValue;
    }
    ol::SynthView view(const char* layer = "b") const {
        ol::SynthView v;
        v.value = [this](std::string_view id) {
            const auto it = raw.find(std::string(id));
            return it != raw.end() ? it->second : 0.0f;
        };
        v.focus = p::Focus("synth", layer);
        v.sample = "SymphStr Leg Soft Amb_ProjectSAM 4.1";
        v.group = "Strings Ensemble";
        v.place = 28, v.count = 71;
        return v;
    }
    ol::Oled screen() const { return ol::synthScreen(view()); }
};

std::vector<ol::Oled> sheet;

int ink(const ol::Oled& o, const ol::Box& b) {
    int n = 0;
    for (int y = b.y0; y <= b.y1; ++y)
        for (int x = b.x0; x <= b.x1; ++x) n += o.at(x, y);
    return n;
}

}  // namespace

int main(int argc, char** argv) {
    std::printf("Displays\n");

    // calibration: the fault count sees what it is asked to see
    {
        ol::Oled o;
        o.text(120, 1, "edge");
        check(o.faults() > 0, "calibration: a text past the right edge is a fault");
        ol::Oled twice;
        twice.text(10, 10, "ENV");
        twice.text(12, 10, "ENV");
        check(twice.faults() > 0, "calibration: a text over another is a fault");
    }
    check(ol::plain("\xC3\x89t\xC3\xA9 \xE2\x82\xAC") == "Ete ?", "an accented name reads without its accents, the rest as ?");
    check(ol::plain("\xC3\xC3\xA9 \xC3") == "?e ?", "a broken UTF-8 name reads as ?, nothing past the table");
    check(ol::shown("Rusty_PWM_\xC3\x89t\xC3\xA9") == "Rusty PWM Ete" && ol::plain("a_b") == "a_b", "a name's underscores show as spaces, and stay where it is typed");
    {
        State s;
        s.raw["synth.b.mode"] = 0.0f;   // SAMPLES
        const auto drawn = [&](const char* sample) {
            auto v = s.view();
            v.sample = sample;
            const auto o = ol::synthScreen(v);
            std::string dots;
            for (int y = 0; y < o.down(); ++y)
                for (int x = 0; x < o.across(); ++x) dots += o.at(x, y) ? '#' : '.';
            return dots;
        };
        check(drawn("Pad One") != drawn("Pad-One"), "calibration: the SYNTH display draws the sample's name");
        check(drawn("Pad_One") == drawn("Pad One"), "its underscore as a space");
    }
    check(ol::Oled::width(ol::Oled::fitted(std::string(60, 'W'), 100)) <= 100, "a long name is cut to its room");

    // every page, every value of its dials
    std::vector<std::string> caps{""};
    for (const auto& c : r::dialCaps()) caps.push_back(c);
    int screens = 0, faults = 0, still = 0;
    const auto look = [&](const ol::Oled& o, const std::string& what) {
        ++screens;
        if (o.faults() == 0) return;
        if (++faults <= 10) std::printf("    %s: %d faults\n", what.c_str(), o.faults());
    };
    for (const auto& cap : caps)
        for (const float mode : {1.0f, 0.0f}) {
            State s;
            s.raw["synth.b.mode"] = mode;
            if (!cap.empty()) s.raw[cap] = 1.0f;
            if (cap == "synth.w2.osc") {   // DUAL reads under W2's saw only: a dash elsewhere
                if (mode < 0.5f) continue;
                s.raw["synth.b.osc.type"] = float(nordvst::synth::kTypeW2);
                s.raw["synth.b.osc.wave"] = float(nordvst::synth::kW2Saw - nordvst::synth::kFirstW2);
            }
            const std::string page = (cap.empty() ? "amp" : cap) + (mode > 0.5f ? "" : " (SAMPLES)");
            look(s.screen(), page);
            sheet.push_back(s.screen());
            if (cap == "synth.waveform") continue;   // its three dials below: each reads in the one before
            for (int d = 0; d < 3; ++d) {
                const auto id = p::focusedId(r::dialParam(d, cap), p::Focus("synth", "b"));
                const auto* spec = p::parameter(id);
                if (spec == nullptr) continue;
                const float start = s.raw[id];
                const int n = spec->kind == p::ParamKind::choice ? spec->optionCount : spec->kind == p::ParamKind::toggle ? 2 : 3;
                std::vector<ol::Oled> seen;
                for (int i = 0; i < n; ++i) {
                    s.raw[id] = spec->kind == p::ParamKind::level ? float(i) * 0.5f : float(i);
                    seen.push_back(s.screen());
                    look(seen.back(), page + " " + id + " " + std::to_string(i));
                }
                s.raw[id] = start;
                for (std::size_t i = 1; i < seen.size(); ++i)
                    if (seen[i] == seen[i - 1]) {
                        ++still;
                        std::printf("    %s: %s %zu draws as %zu does\n", page.c_str(), id.c_str(), i, i - 1);
                    }
            }
        }
    // the envelopes are one line: no column after the peak stands higher than the one before it, and
    // the key goes up at a level RELEASE can be read from
    {
        constexpr int top = 31, floor = 52, up = 88;
        int drawn = 0, rises = 0, low = 0;
        const auto levelAt = [&](const ol::Oled& o, int x) {   // in dots over the floor
            int y = top;
            while (y < floor && !o.at(x, y)) ++y;
            return floor - y;
        };
        const auto page = [&](const char* cap, float attack, float decay, float release, int sustain) {
            State s;
            if (*cap != 0) s.raw[cap] = 1.0f;
            const std::array<float, 3> at{attack, decay, release};
            for (int d = 0; d < 3; ++d) s.raw[p::focusedId(r::dialParam(d, cap), p::Focus("synth", "b"))] = at[std::size_t(d)];
            s.raw["synth.b.ampenv.sustain"] = s.raw["synth.b.fenv.sustain"] = float(sustain);   // OFF, then 0..127
            return s.screen();
        };
        const std::array<float, 6> dial{0.0f, 0.25f, 0.55f, 0.8f, 0.99f, 1.0f};
        for (const char* cap : {"", "synth.fenv", "synth.osc.env"})
            for (const float a : dial)
                for (const float d : dial)
                    for (const float rel : dial)
                        for (const int sustain : {0, 1, 65, 128}) {
                            const auto o = page(cap, a, d, rel, sustain);
                            look(o, "an envelope");
                            int x = 2;
                            while (x < up && levelAt(o, x) < floor - top) ++x;
                            for (++x; x <= 125; ++x) rises += levelAt(o, x) > levelAt(o, x - 1);
                            low += levelAt(o, up) < 4;
                            ++drawn;
                        }
        check(rises == 0, std::to_string(drawn) + " envelopes, " + std::to_string(rises) + " rises after the peak");
        check(low == 0, "the key goes up 4 dots over the floor at least: " + std::to_string(low) + " lower");
        const auto keyUp = [&](const char* cap, float decay, int sustain) { return levelAt(page(cap, 0.2f, decay, 0.3f, sustain), up); };
        check(keyUp("", 0.2f, 0) < keyUp("", 0.6f, 0) && keyUp("", 0.6f, 0) < keyUp("", 0.9f, 0) && keyUp("", 1.0f, 0) == floor - top,
              "DECAY longer, the key goes up at a higher level; Inf, at full level");
        check(keyUp("", 0.9f, 65) == 11 && keyUp("synth.fenv", 0.2f, 65) == 11 && keyUp("", 0.5f, 128) == floor - top,
              "SUSTAIN set, it goes up at SUSTAIN's: half way at 64, full at 127");
        check(page("synth.osc.env", 0.2f, 0.5f, 0.3f, 65) == page("synth.osc.env", 0.2f, 0.5f, 0.3f, 0), "the oscillator's has none");
        // the times over the line are the Stage 4's own, read off its three pages (tools/ns4_env_times.py)
        struct Times { int attack, decay, release; const char *a, *d, *r; };
        constexpr Times kTimes[] = {{64, 1, 2, "1.02 s", "3.5 ms", "4.0 ms"}, {127, 127, 127, "45 s", "Inf", "45 s"}};
        for (const char* cap : {"", "synth.fenv", "synth.osc.env"})
            for (const auto& t : kTimes) {
                const auto shown = page(cap, float(t.attack) / 127.0f, float(t.decay) / 127.0f, float(t.release) / 127.0f, 0);
                ol::Oled want;
                const char* times[] = {t.a, t.d, t.r};
                for (int d = 0; d < 3; ++d) want.text(ol::synth_screen::kDialX[std::size_t(d)], 21, times[d], true, ol::Align::centre);
                bool same = true;
                for (int y = 21; y < 29; ++y)
                    for (int x = 0; x < ol::kWidth; ++x) same = same && shown.at(x, y) == want.at(x, y);
                check(same, std::string(*cap != 0 ? cap : "AMP") + " shows " + t.a + ", " + t.d + ", " + t.r);
            }
        for (const auto& [a, d, rel, sustain] : {std::tuple{0.39f, 0.55f, 0.5f, 0}, {0.0f, 0.2f, 0.8f, 0}, {0.2f, 1.0f, 0.5f, 0}, {0.2f, 0.5f, 0.5f, 90}})
            sheet.push_back(page("", a, d, rel, sustain));
    }

    // every wave of the oscillator, with and without the WAVE tables
    {
        namespace sy = nordvst::synth;
        std::set<std::string> names;
        State s;
        s.raw["synth.b.mode"] = 1.0f;
        s.raw["synth.waveform"] = 1.0f;
        int drawnWaves = 0;
        ol::Oled last;
        for (int t = 0; t < 4; ++t)
            for (int c = 0; c < sy::kCatPositions; ++c)
                for (int w = 0; w < sy::kWavePositions; ++w) {
                    s.raw["synth.b.osc.type"] = float(t), s.raw["synth.b.osc.cat"] = float(c), s.raw["synth.b.osc.wave"] = float(w);
                    const int wave = sy::selectedWave(t, c, w);
                    if (!names.insert(std::to_string(wave)).second) continue;
                    const auto o = s.screen();
                    look(o, "wave " + std::to_string(wave) + " " + ol::synth_screen::waveName(wave));
                    if (o == last) ++still, std::printf("    wave %d draws as the one before it\n", wave);
                    last = o;
                    ++drawnWaves;
                    auto v = s.view();
                    v.waveError = "unsupported OS";
                    look(ol::synthScreen(v), "wave " + std::to_string(wave) + " without its table");
                    if (t < 2 && (w < 2 || t == 0)) sheet.push_back(o);
                }
        int cut = 0;   // W2 ANALOG's names, beside the layer's mark: whole
        for (int i = 0; i < sy::kW2AnalogWaves; ++i) cut += ol::Oled::width(ol::synth_screen::waveName(sy::kFirstW2 + i)) > 116;
        check(cut == 0, "W2 ANALOG's names fit the line: " + std::to_string(cut) + " cut");
        check(drawnWaves == sy::kSelectableWaves, "every selectable wave is drawn: " + std::to_string(drawnWaves));
    }
    {
        State s;
        auto v = s.view();
        v.sounds = false;
        look(ol::synthScreen(v), "silent");
        sheet.push_back(ol::synthScreen(v));
        v = s.view();
        s.raw["synth.waveform"] = 1.0f;
        v.sample.clear(), v.group.clear(), v.place = 0;
        look(ol::synthScreen(v), "no sample");
    }
    check(screens > 1000 && faults == 0, std::to_string(screens) + " SYNTH screens, " + std::to_string(faults) + " with a fault");
    check(still == 0, "each dial's step moves the picture");

    // a Wave 2 table by its record's name, and why it is missing
    {
        namespace sy = nordvst::synth;
        State s;
        s.raw["synth.waveform"] = 1.0f, s.raw["synth.b.mode"] = 1.0f;
        s.raw["synth.b.osc.type"] = float(sy::kTypeW2), s.raw["synth.b.osc.cat"] = 1.0f, s.raw["synth.b.osc.wave"] = 54.0f;
        const auto with = [&](const char* name) {
            sy::w2::WaveTableImage image;
            image.tables.resize(sy::w2::kWaveTables);
            image.tables.back().name = name;
            auto v = s.view();
            v.w2Tables = &image;
            check(ol::synth_screen::waveName(sy::kFirstW2Fm - 1, &image) == "W2 " + std::string(name),
                  std::string("the last position reads its record's name, ") + name);
            look(ol::synthScreen(v), name);
            return ol::synthScreen(v);
        };
        const auto one = with("One"), longest = with("WWWWWWWWWWWWW");   // the image's longest name has 13
        check(!(one == longest), "the display shows the name");
        auto v = s.view();
        const sy::w2::WaveTableImage unread;   // loaded, without its image
        v.w2Tables = &unread;
        const auto missing = ol::synthScreen(v);
        look(missing, "no Wave 2 image");
        const ol::Box frame{0, 25, 127, 43};   // the "Unavailable" frame
        check(ink(missing, frame) > 2 * 128 && ink(one, frame) == 0 && missing == s.screen(),
              "without the image the display says so");
        sheet.push_back(missing);
        s.raw["synth.waveform"] = 0.0f, s.raw["synth.w2.osc"] = 1.0f;
        const auto zero = s.screen();
        s.raw["synth.b.osc.dual"] = 3.0f;
        check(zero == s.screen(), "DUAL shows its dash on a wave table");
        s.raw["synth.b.osc.cat"] = 0.0f, s.raw["synth.b.osc.wave"] = float(sy::kW2Saw - sy::kFirstW2);
        check(!(zero == s.screen()), "calibration: and not on ANALOG's saw");
        sheet.push_back(one), sheet.push_back(longest);
    }
    // a Wave 2 FM wave by its category and number, and why it is missing (wave2-port ticket 96)
    {
        namespace sy = nordvst::synth;
        const int b16 = sy::selectedWave(sy::kTypeW2, 3, 16);
        check(b16 == sy::kFirstW2Fm + 25 + 16 && sy::w2FmWave(b16) == 64 + 16 && ol::synth_screen::waveName(b16) == "W2 B Harmonic"
                  && sy::waveNames(b16).wave == "partial 16",
              "W2 CAT 3 WAVE 16 is bank 1 wave 80, B Harmonic's partial 16");
        State s;
        s.raw["synth.waveform"] = 1.0f, s.raw["synth.b.mode"] = 1.0f;
        s.raw["synth.b.osc.type"] = float(sy::kTypeW2), s.raw["synth.b.osc.cat"] = 3.0f, s.raw["synth.b.osc.wave"] = 16.0f;
        sy::w2::FmBank bank;
        bank.waves.resize(sy::w2::kBank1Waves);
        auto v = s.view();
        v.w2Fm = &bank;
        const auto with = ol::synthScreen(v);
        const auto without = s.screen();
        const ol::Box frameTop{0, 25, 127, 25};
        check(ink(without, frameTop) == 128 && ink(with, frameTop) < 128, "without fm_words.bin the display says so");
        look(without, "no fm_words.bin");
        sheet.push_back(with), sheet.push_back(without);

        // the ratio shown is fm.h's waveName, the operators the routine the wave's words run (ticket 06)
        for (int w = 0; w < sy::w2::kBank1Waves; ++w)
            bank.waves[std::size_t(w)].routine = (w >> 6) % 5 == 0 || (w >> 6) % 5 == 4 ? sy::w2::Oscillator::Routine::Fm
                                                                                     : sy::w2::Oscillator::Routine::FmChain;
        // the ratio once, as WAVE's value (a partial without its word); the operators alone in the
        // picture's band, a clear dot inside each box
        namespace fs = ol::synth_screen;
        const int fmLeft = fs::kFmPairsX.front();
        const ol::Box ratioBox{fs::kDialX[2] - 24, 46, 127, 54};
        const auto ratioOf = [](std::string name) {
            if (const std::string_view partial = "partial "; name.starts_with(partial)) name.erase(0, partial.size());
            ol::Oled o;
            o.text(fs::kDialX[2], 46, name, true, ol::Align::centre);
            return o;
        };
        const auto same = [&](const ol::Oled& a, const ol::Oled& b, const ol::Box& box) {
            for (int y = box.y0; y <= box.y1; ++y)
                for (int x = box.x0; x <= box.x1; ++x)
                    if (a.at(x, y) != b.at(x, y)) return false;
            return true;
        };
        const auto clearInside = [&](const ol::Oled& o, int x0) {
            const int x1 = x0 + fs::kFmBoxW - 2, top = fs::kFmTop + 1, bottom = fs::kFmTop + fs::kFmBoxH - 2;
            return ink(o, {x0 + 1, top, x1, top}) + ink(o, {x0 + 1, bottom, x1, bottom}) + ink(o, {x0 + 1, top, x0 + 1, bottom})
                       + ink(o, {x1, top, x1, bottom})
                   == 0;
        };
        int shown = 0, wrong = 0, alone = 0, routines = 0, clear = 0;
        for (int cat = sy::kW2FmCat; cat < sy::kCatPositions; ++cat)
            for (int place = 0; place < sy::kWavePositions; ++place) {
                s.raw["synth.b.osc.cat"] = float(cat), s.raw["synth.b.osc.wave"] = float(place);
                const int w = sy::selectedWave(sy::kTypeW2, cat, place);
                const auto f = sy::fmWave(w - sy::kFirstW2Fm);
                auto fv = s.view();
                fv.w2Fm = &bank;
                const auto o = ol::synthScreen(fv);
                look(o, "W2 FM cat " + std::to_string(cat) + " wave " + std::to_string(place));
                shown += same(o, ratioOf(sy::fm::waveName(f.bank, f.wave)), ratioBox);
                // calibration: the next wave's name is another, and the screen does not show it
                wrong += same(o, ratioOf(sy::fm::waveName(f.bank, f.wave + 1)), ratioBox);
                // Fm's first box left of FmChain's row: a full column there for Fm only
                const bool pairs = bank.waves[std::size_t(sy::w2FmWave(w))].routine == sy::w2::Oscillator::Routine::Fm;
                const auto& xs = pairs ? std::span<const int>(fs::kFmPairsX) : std::span<const int>(fs::kFmChainX);
                alone += ink(o, {0, 23, xs.front() - 1, 44}) + ink(o, {xs.back() + fs::kFmBoxW, 23, 127, 44}) == 0;
                routines += (ink(o, {fmLeft, fs::kFmTop, fmLeft, fs::kFmTop + fs::kFmBoxH - 1}) == fs::kFmBoxH) == pairs;
                bool inside = true;
                for (const int x0 : xs) inside = inside && clearInside(o, x0);
                clear += inside;
            }
        // two pinned as written, the rule above being the painter's own: A Harmonic 1, B Inharm 18
        const auto at = [&](int cat, int place) {
            s.raw["synth.b.osc.cat"] = float(cat), s.raw["synth.b.osc.wave"] = float(place);
            auto fv = s.view();
            fv.w2Fm = &bank;
            return ol::synthScreen(fv);
        };
        const auto literal = [](const char* text) {
            ol::Oled o;
            o.text(fs::kDialX[2], 46, text, true, ol::Align::centre);
            return o;
        };
        check(same(at(sy::kW2FmCat, 0), literal("0.5"), ratioBox) && same(at(sy::kW2FmCat + 6, 17), literal("+5 st"), ratioBox),
              "W2 FM: WAVE reads 0.5 on A Harmonic's first, +5 st on B Inharm's 18th");
        const int positions = (sy::kCatPositions - sy::kW2FmCat) * sy::kWavePositions;
        check(shown == positions, "W2 FM: the ratio shown is fm.h waveName at every position (" + std::to_string(shown) + ")");
        check(wrong == 0, "calibration: and not the next wave's (" + std::to_string(wrong) + ")");
        check(alone == positions, "W2 FM: nothing else in the operators' band, the ratio said once (" + std::to_string(alone) + ")");
        check(routines == positions, "W2 FM: the operators drawn are the wave's routine's (" + std::to_string(routines) + ")");
        check(clear == positions, "W2 FM: a clear dot between each letter and its box (" + std::to_string(clear) + ")");
    }

    // DUAL's dash: the same picture at every value, on another type and in SAMPLES
    {
        namespace sy = nordvst::synth;
        State s;
        s.raw["synth.w2.osc"] = 1.0f, s.raw["synth.b.osc.wave"] = float(sy::kW2Saw - sy::kFirstW2);   // W2: the saw
        const auto at = [&](float mode, int type, int dual) {
            s.raw["synth.b.mode"] = mode, s.raw["synth.b.osc.type"] = float(type), s.raw["synth.b.osc.dual"] = float(dual);
            look(s.screen(), "DUAL " + std::to_string(dual) + " on type " + std::to_string(type));
            return s.screen();
        };
        for (int type : {sy::kTypeAnalog, sy::kTypeWave, sy::kTypeFm})
            check(at(1.0f, type, 0) == at(1.0f, type, 3), "DUAL shows a dash outside W2, type " + std::to_string(type));
        check(at(0.0f, sy::kTypeW2, 0) == at(0.0f, sy::kTypeW2, 3), "and in SAMPLES");
        check(!(at(1.0f, sy::kTypeW2, 0) == at(1.0f, sy::kTypeW2, 3)), "W2 SAW shows its value");
        const int x = ol::synth_screen::kDialX[0];
        check(ink(at(1.0f, sy::kTypeAnalog, 0), {x - 6, 21, x + 6, 50}) == 9, "the dash is 9 dots, alone over DUAL");
        sheet.push_back(at(1.0f, sy::kTypeAnalog, 0));
    }

    // the focused layer's values, not layer A's
    {
        State s;
        s.raw["synth.fenv"] = 1.0f;
        const auto before = s.screen();
        s.raw["synth.a.fenv.attack"] = 1.0f;
        check(s.screen() == before, "layer A's ATTACK leaves layer B's page alone");
        s.raw["synth.b.fenv.attack"] = 1.0f;
        check(!(s.screen() == before), "layer B's moves it");
    }

    // the MENU's pages (patch-nav tickets 19, 22, 24)
    {
        for (const char* source : {"Wheel", "A.Touch", "Pedal"}) {
            const auto morph = ol::morphScreen(source);
            check(morph.faults() == 0 && ink(morph, ol::kListKey) > 0, std::string("MORPH ") + source + " ASSIGN fits, EXIT in its box");
            sheet.push_back(morph);
        }
        const auto info = ol::infoScreen({"PIANO INFO", "White Grand XL 6.2", {{"Type", "Grand"}, {"Version", "6.2"}, {"Size", "198.4 MB"}}});
        check(info.faults() == 0 && ink(info, ol::kListKey) > 0, "PIANO INFO fits, EXIT in its box");
        check(ol::infoScreen({"PIANO INFO", std::string(40, 'W'), {{"Type", std::string(40, 'W')}}}).faults() == 0, "its long names are cut");
        check(ol::versionText(610) == "6.1" && ol::versionText(424) == "4.24" && ol::versionText(300) == "3.0" && ol::versionText(301) == "3.01", "a header's version as the file names write it");
        check(ol::sizeText(1 << 20) == "1.0 MB" && ol::sizeText(173004012) == "165.0 MB" && ol::sizeText(0) == "0.0 MB", "a size in MB");
        State s;
        s.raw["synth.waveform"] = 1.0f;
        auto v = s.view(), longer = v;
        v.version = longer.version = "4.24", v.size = "99.9 MB", longer.size = "99.9 MB and more";
        sheet.push_back(ol::synthScreen(v));
        check(sheet.back().faults() == 0 && !(sheet.back() == s.screen()), "a sample's version and size stand in its category's place");
        // KEEP EDITS, over any page of the display (ticket 28)
        auto kept = s.view();
        kept.keepEdits = true;
        sheet.push_back(ol::synthScreen(kept));
        check(sheet.back().faults() == 0 && !(sheet.back() == s.screen()) && ink(sheet.back(), {30, 55, 96, 63}) > 100, "KEEP EDITS fits, in the dials' place");
        s.raw["synth.waveform"] = 0.0f;
        auto elsewhere = s.view();
        elsewhere.keepEdits = true;
        check(ol::synthScreen(elsewhere) == sheet.back(), "the same over the envelope's page");
        check(ol::Oled::width("Version 4.24  99.9 MB") <= ol::kWidth - 16 && !(ol::synthScreen(longer) == sheet.back()), "whole");
        sheet.push_back(info);
    }
    {
        namespace zo = nordvst::zones;
        const auto inside = [](const ol::Box& b) { return b.x0 >= 0 && b.y0 >= 0 && b.x1 < ol::kWidth && b.y1 < ol::kHeight; };
        int bad = 0, drawn = 0;
        std::vector<ol::Oled> seen;
        for (int k = 0; k < 3; ++k)
            for (const bool fade : {false, true})
                for (int value = 0; value < (fade ? 3 : 11); ++value) {
                    ol::SplitView v{{}, k, fade};
                    v.split.point = {false, false, false};
                    v.split.point[std::size_t(k)] = true;
                    (fade ? v.split.width : v.split.position)[std::size_t(k)] = value;
                    const auto o = ol::splitScreen(v);
                    ++drawn, bad += o.faults();
                    if (std::find(seen.begin(), seen.end(), o) == seen.end()) seen.push_back(o);
                }
        check(bad == 0 && int(seen.size()) == drawn, "KEYBOARD SPLIT: every note and crossfade of each point fits and draws its own picture");
        for (const auto& row : {ol::kSplitBoxes.points, ol::kSplitBoxes.notes, ol::kSplitBoxes.fades})
            for (const auto& box : row) check(inside(box), "its boxes are on the display");
        ol::SplitView v{{{true, true, true}, {1, 4, 7}, {0, 1, 2}}, 1, false};
        sheet.push_back(ol::splitScreen(v));
        for (int i = 0; i < 12; ++i) v.split = ol::splitStepped(v, 1);
        check(v.split.position == std::array<int, 3>{1, 6, 7}, "Mid turned up stops under High");
        v.split = ol::splitStepped(v, -1);
        check(v.split.position[1] == 5, "and comes back at once");
        v.fade = true;
        v.split = ol::splitStepped(v, 1), v.split = ol::splitStepped(v, 1);
        check(v.split.width == std::array<int, 3>{0, 2, 2}, "its crossfade stops at 12");
        v.split.point[1] = false;
        check(zo::pack(ol::splitStepped(v, -1)) == zo::pack(v.split), "a point off does not move");
    }

    // STORE PROGRAM AS and TO (patch-nav ticket 24)
    {
        namespace cat = nordvst::category;
        ol::NameView v{"White Grand 2", 0, 13};
        sheet.push_back(ol::nameScreen(v));
        int bad = 0;
        for (int c = -1; c < int(cat::kProgramCategories.size()); ++c)
            for (const std::string name : {"", "i", "White Grand 2", "WWWWWWWWWWWWWWWW", "a b c d"})
                for (int at = 0; at <= int(name.size()); ++at)
                    for (const bool small : {false, true}) bad += ol::nameScreen({name, c, at, small}).faults();
        check(bad == 0, "STORE PROGRAM AS: every category, cursor and letters fit");
        check(!(ol::nameScreen({"abc", -1, 1}) == ol::nameScreen({"abc", -1, 2})) && !(ol::nameScreen({"abc", -1, 1}) == ol::nameScreen({"abc", 0, 1})),
              "the cursor and the category show");
        for (int i = 0; i < ol::kLetterRows * ol::kLetterColumns; ++i) {
            auto shown = ol::nameScreen({"", -1, 0});
            check(ink(shown, ol::letterBox(i)) > 0, "a character in each box");
            check(ol::letterBox(i).y1 < ol::kStoreBoxes.letters.y0, "above the keys");
        }

        ol::NameView n{"abc", -1, 1};
        ol::typed(n, 'X');
        check(n.name == "aXc" && n.cursor == 2, "a character typed replaces the one at the cursor");
        ol::inserted(n);
        check(n.name == "aX c" && n.cursor == 2, "Ins: a space there");
        ol::erased(n);
        check(n.name == "aXc" && n.cursor == 2, "Del: away");
        ol::moved(n, 5);
        ol::typed(n, 'd');
        check(n.name == "aXcd" && n.cursor == 4, "at the end, added");
        ol::erased(n);
        check(n.name == "aXc" && n.cursor == 3, "Del from the end: the last");
        ol::inserted(n);
        ol::typed(n, 'e');
        check(n.name == "aXc e", "Ins at the end: a space, then the next");
        for (int i = 0; i < 40; ++i) ol::typed(n, 'z');
        ol::moved(n, -99);
        ol::inserted(n);
        check(n.name.size() == ol::kNameLength && n.cursor == 0, "16 characters at most");
        ol::NameView none;
        ol::erased(none);
        ol::moved(none, -1);
        check(none.name.empty() && none.cursor == 0, "nothing to erase");

        bad = 0;
        for (int c = -1; c < int(cat::kProgramCategories.size()); ++c) bad += ol::categoryScreen(c).faults();
        check(bad == 0, "CATEGORY: each one fits");
        check(!(ol::categoryScreen(-1) == ol::categoryScreen(0)), "the one chosen framed");
        // PSTICK/RNG's ranges, as drawn and approved on 2026-12-17
        bad = 0;
        for (const char layer : {'A', 'B', 'C'})
            for (int i = 0; i < int(std::size(nordvst::panel::ksynth_pedal_range_options)); ++i) bad += ol::bendScreen(layer, i).faults();
        check(bad == 0 && !(ol::bendScreen('A', 1) == ol::bendScreen('B', 1)), "PITCH STICK RANGE: every range fits, under its layer's letter");
        check(ol::bendName(1) == "\xB1" "2 semi" && ol::bendName(9) == "+2/-24 semi", "named as the firmware does");
        sheet.push_back(ol::bendScreen('B', 1)), sheet.push_back(ol::bendScreen('B', 8));
        sheet.push_back(ol::categoryScreen(4));

        const ol::PlaceView to{"A:34", "Mes programmes", "", "White Grand 2"};
        auto taken = to;
        taken.there = std::string(40, 'W'), taken.name = std::string(16, 'W'), taken.address = "H:88";
        check(ol::placeScreen(to).faults() == 0 && ol::placeScreen(taken).faults() == 0, "STORE PROGRAM TO fits");
        sheet.push_back(ol::placeScreen(to));
    }

    // the MENU
    {
        ol::MenuView v;
        namespace pl = nordvst::places;
        v.address = "A:21", v.name = "White Grand", v.count = 767;
        {   // edited: the Stage 4's E against the number, the name clear of it on the widest one too
            auto plain = v, edited = v;
            edited.edited = true;
            const auto a = ol::menuScreen(plain), b = ol::menuScreen(edited);
            int more = 0, less = 0, right = 0;
            for (int y = 0; y < ol::kHeight; ++y)
                for (int x = 0; x < ol::kWidth; ++x) {
                    if (a.at(x, y) == b.at(x, y)) continue;
                    (b.at(x, y) ? more : less) += 1;
                    right = std::max(right, x);
                }
            const int at = ol::Oled::width("A:21") + 1;
            bool same = true;   // the firmware's dots (OS v1.66, run 2026-12-16)
            const char* const glyph[] = {"#####", "#...#", "#.###", "#...#", "#.###", "#...#", "#####"};
            for (int y = 0; y < 7; ++y)
                for (int x = 0; x < 5; ++x) same = same && b.at(at + x, y) == (glyph[y][x] == '#');
            check(same && less == 0 && right < 26, "edited: the E after A:21, and nothing else moves (" + std::to_string(more) + " dots)");
            edited.address = "H:88";
            const auto wide = ol::menuScreen(edited);
            bool clear = true;
            for (int y = 0; y < 9; ++y) clear = clear && !wide.at(ol::Oled::width("H:88") + 6, y);
            check(clear, "after H:88 too, the name clear of it");
        }
        const char* const sounds[] = {"White Grand XL 6.2", "SymphStr Leg Soft", "Saw Classic", "Flute"};
        for (int i = 0; i < pl::kCount; ++i) v.places[std::size_t(i)] = {sounds[i % 4], i < 4};
        const auto program = ol::menuScreen(v);
        check(program.faults() == 0, "the program view fits");
        sheet.push_back(program);
        // each layer the one a sound goes to in turn: inverted alone, and alone with its arrows
        for (int to = 0; to < pl::kCount; ++to) {
            v.to = to;
            const auto o = ol::menuScreen(v);
            const auto b = ol::menuBoxes(false, 0, to, false);
            check(o.faults() == 0 && ink(o, b.title) > 0 && ink(o, b.back) > 0 && ink(o, b.on) > 0 && ink(o, b.list) > 0 && ink(o, b.browse) > 0,
                  "the program's line and the keys, drawn in their boxes");
            for (int i = 0; i < pl::kCount; ++i) {
                const auto& p = b.places[std::size_t(i)];
                const int area = (p.row.x1 - p.row.x0 + 1) * (p.row.y1 - p.row.y0 + 1);
                check((2 * ink(o, p.row) > area) == (i == to) && p.back.empty() == (i != to) && p.on.empty() == (i != to),
                      std::string(pl::kPlaces[i].name) + (i == to ? ": inverted, with its arrows" : ": neither"));
            }
            if (to == 2) sheet.push_back(o);
        }
        auto off = v;
        off.places[1].on = false;
        check(!(ol::menuScreen(off) == ol::menuScreen(v)), "a layer off shows it");
        auto note = v;
        note.note = true;
        check(ol::menuScreen(note).faults() == 0 && !ol::menuBoxes(false, 0, 0, true).note.empty(), "NOTE at the right of the keys");
        sheet.push_back(ol::menuScreen(note));
        auto wide = v;
        wide.name = "Supreme Mdrn Whl Extra Long";
        for (auto& p : wide.places) p.sound = std::string(40, 'W');
        check(ol::menuScreen(wide).faults() == 0, "names too wide for the display are cut, not drawn past it");
        sheet.push_back(ol::menuScreen(wide));

        auto turned = v;
        turned.hintLabel = "Delay Tempo", turned.hintValue = "1/16D";
        const auto popup = ol::menuScreen(turned);
        check(popup.faults() == 0 && !(popup == ol::menuScreen(v)), "a knob's subdivision fits between the program and the keys");
        std::string wrong;
        for (const auto& knob : nordvst::knobs::kKnobs)
            for (const std::string text : knob.texts) {
                turned.hintLabel = knob.name, turned.hintValue = text;
                if (ol::menuScreen(turned).faults() != 0 || ol::plain(knob.name + text) != knob.name + text
                    || ol::Oled::fitted(knob.name, ol::kWidth - 4) != knob.name || ol::Oled::fitted(text, ol::kWidth - 4) != text)
                    wrong += std::string(knob.name) + " " + text + "; ";
            }
        check(wrong.empty(), "every knob's name and values fit there: " + wrong);
        std::string cut;   // a Morph being set: start|end, the widest of each knob's twice
        for (const auto& knob : nordvst::knobs::kKnobs) {
            std::string widest;
            for (const std::string text : knob.texts)
                if (ol::Oled::width(text) > ol::Oled::width(widest)) widest = text;
            const auto pair = widest + "|" + widest;
            if (ol::Oled::fitted(pair, ol::kWidth - 4) != pair || ol::plain(pair) != pair) cut += std::string(knob.name) + " " + pair + "; ";
        }
        check(cut.empty(), "a Morph's start and end fit there too: " + cut);
        for (const auto& [label, value] : {std::pair{"Oscillator Env Amount", "+9.8"}, {"Level Synth A", "-12.2 dB"}, {"Filter Frequency", "554 Hz"}}) {
            turned.hintLabel = label, turned.hintValue = value;
            sheet.push_back(ol::menuScreen(turned));
        }
        turned.hintLabel = "Delay Tempo", turned.hintValue = "1/16D";
        turned.listing = true;
        check(ol::menuScreen(turned) == popup, "and takes the list's place while it shows");
        sheet.push_back(popup);

        // OCTAVE SHIFT's slider, the firmware's dots (OS v1.66, run 2026-12-16: columns 90 to 126 of its rows 55 to 62)
        {
            const std::pair<int, std::array<const char*, 8>> sliders[] = {
                {-2, {"..................#..................", "............#........................", "............#........................",
                      "#..#..#..#..#######..#..#..#..#..#..#", "#..#..#..#..#######..#..#..#..#..#..#", "............#........................",
                      "............#........................", "..................#.................."}},
                {0, {"..................#..................", ".....................................", "..................#..................",
                     "#..#..#..#..#..#..#..#..#..#..#..#..#", "#..#..#..#..#..#..#..#..#..#..#..#..#", "..................#..................",
                     ".....................................", "..................#.................."}},
                {1, {"..................#..................", ".....................#...............", ".....................#...............",
                     "#..#..#..#..#..#..####..#..#..#..#..#", "#..#..#..#..#..#..####..#..#..#..#..#", ".....................#...............",
                     ".....................#...............", "..................#.................."}}};
            for (const auto& [by, rows] : sliders) {
                auto octave = v;
                octave.hintLabel = "Octave Shift", octave.hintValue = (by > 0 ? "+" : "") + std::to_string(by), octave.hintSlider = by;
                const auto o = ol::menuScreen(octave);
                int off = 0;
                for (int y = 0; y < 8; ++y)
                    for (int x = 0; x < 37; ++x) off += o.at(90 + x, 31 + y) != (rows[std::size_t(y)][x] == '#');
                check(o.faults() == 0 && off == 0, "OCTAVE SHIFT " + octave.hintValue + ": its slider, " + std::to_string(off) + " dots off the firmware's");
                sheet.push_back(o);
            }
        }

        // the MASTER CLOCK page
        const auto own = ol::clockScreen({.bpm = 120, .beat = 0, .sync = 0});
        sheet.push_back(own);
        const auto set = ol::clockBoxes(false), shown = ol::clockBoxes(true);
        for (const auto& [name, box] : {std::pair{"tempo", set.tempo}, {"back", set.back}, {"on", set.on}, {"EXIT", ol::kListKey}, {"TAP", set.tap}, {"KBS", set.sync}})
            check(own.faults() == 0 && ink(own, box) > 0, std::string("MASTER CLOCK, ") + name + ": drawn in its box");
        // the TRANSPOSE page, its number clear of its arrows
        for (const int by : {-6, 0, 3}) {
            const auto page = ol::transposeScreen(by);
            sheet.push_back(page);
            for (const auto& box : {set.tempo, set.back, set.on, ol::kListKey}) check(page.faults() == 0 && ink(page, box) > 0, "TRANSPOSE " + std::to_string(by) + ": drawn in its box");
            check(ink(page, {set.tempo.x1 + 1, set.tempo.y0, set.back.x0 - 1, set.tempo.y1}) == 0, "its number ends before the arrows");
        }
        const auto external = ol::clockScreen({.bpm = 240, .external = true, .beat = 2, .sync = 2});
        sheet.push_back(external);
        check(external.faults() == 0 && ink(external, set.back) == 0 && ink(external, set.on) == 0 && ink(external, set.tap) == 0
                  && shown.tempo.empty() && shown.back.empty() && shown.on.empty() && shown.tap.empty() && !shown.sync.empty(),
              "an external tempo has nothing to set it by");
        const auto edge = [](const ol::Oled& o, int y0, int y1) {   // its last lit column over those rows
            int x = ol::kWidth - 1;
            while (x > 0 && ink(o, {x, y0, x, y1}) == 0) --x;
            return x;
        };
        for (const int sync : {0, 1, 2}) {
            const auto page = ol::clockScreen({.sync = sync});
            check(edge(page, 42, 50) == edge(page, 14, 19), "Keyboard Sync's value ends where the beat boxes do");
        }

        v.listing = true, v.title = "Program", v.category = "Piano Acoustic", v.current = 1;
        v.rows = {"A:18 Shoreline Whl", "A:21 White Grand", "A:22 Classic Wurly", "A:23 Pearl Upright gjpqy"};
        const auto listed = ol::menuScreen(v);
        check(listed.faults() == 0, "the list view fits");
        sheet.push_back(listed);
        const auto l = ol::menuBoxes(true, 0, 0, false);
        check(ink(listed, l.up) > 0 && ink(listed, l.down) > 0 && l.title.empty() && l.on.empty() && l.places[0].row.empty(), "its arrows drawn in their boxes, the program view's parts gone");
        auto moved = v;
        moved.current = 2;
        check(!(ol::menuScreen(moved) == listed), "the frame follows the current row");
        check(ol::Oled::fitted(v.category, ol::kWidth - 10 - ol::Oled::width(v.title)) == v.category, "the longest program category fits beside the title");
        check(l.browse.empty() && l.sorts[2].x1 == ol::kWidth - 1 && l.sorts[0].x0 > l.list.x1, "Num, Abc and Cat between EXIT and the right edge");
        for (int s = 0; s < nordvst::menu::kSorts; ++s) {
            auto sorted = v;
            sorted.sort = nordvst::menu::Sort(s);
            const auto o = ol::menuScreen(sorted);
            int most = 0, lit = -1;   // the key lit is the one with the most ink
            for (int k = 0; k < nordvst::menu::kSorts; ++k) {
                const auto& box = l.sorts[std::size_t(k)];
                const int share = 100 * ink(o, box) / ((box.x1 - box.x0 + 1) * (box.y1 - box.y0 + 1));
                if (share > most) most = share, lit = k;
            }
            check(o.faults() == 0 && lit == s, std::string(ol::kSortNames[std::size_t(s)]) + ": its key lit");
            if (s > 0) sheet.push_back(o);
        }
        // a list of synth presets: the layers they can go to in its title, the one they go to clear
        auto presets = v;
        presets.title = "Synth preset", presets.layers = "ABC";
        presets.rows = {"1:15 Warm Pad", "1:16 Big Analog Pluck", "1:17 Soft Brass", "1:18 Glass Bells"};
        const auto tabs = ol::menuBoxes(true, 3, 0, false).layers;
        for (int to = 0; to < 3; ++to) {
            presets.layer = to;
            const auto o = ol::menuScreen(presets);
            int least = 1 << 20, clear = -1;
            for (int i = 0; i < 3; ++i)
                if (const int n = ink(o, tabs[std::size_t(i)]); n < least) least = n, clear = i;
            check(o.faults() == 0 && clear == to, std::string("the presets go to ") + "ABC"[to] + ": its letter alone is clear");
            if (to == 1) sheet.push_back(o);
        }
        check(tabs[0].x0 > 3 + ol::Oled::width(presets.title), "and they stand clear of the title");
        auto groups = v;
        groups.sort = nordvst::menu::Sort::cat, groups.title = "Category", groups.category = "Program";
        groups.rows = {"Organ/Acc", "Piano Acoustic", "Piano Electric", "Seq/Arp"}, groups.counts = {"33", "57", "60", "26"};
        check(ol::menuScreen(groups).faults() == 0 && !(ol::menuScreen(groups) == listed), "the groups, each with its count, fit");
        sheet.push_back(ol::menuScreen(groups));
        v.category = std::string(40, 'W'), v.rows.fill(std::string(60, 'W')), v.counts.fill("1234");
        check(ol::menuScreen(v).faults() == 0, "long rows are cut, clear of their counts");

        v.messageTitle = "NOTE";
        v.message = ol::wrapped("A: ARP GATE mode not ported: the arpeggiator off\nPIANO TIMBRE 6 (Clav EQ): OFF kept\n" + std::string(80, 'W'));
        check(v.message.size() >= 5, "a message wraps at the spaces and at its line ends: " + std::to_string(v.message.size()) + " lines");
        check(ol::menuScreen(v).faults() == 0, "and each line fits");
        sheet.push_back(ol::menuScreen(v));
        check(ol::wrapped("").empty(), "no text, no line");
    }

    if (argc > 1) {
        constexpr int columns = 6, gap = 6;
        const int rows = (int(sheet.size()) + columns - 1) / columns, w = columns * (ol::kWidth + gap), h = rows * (ol::kHeight + gap);
        std::vector<unsigned char> image(std::size_t(w * h), 90);
        for (std::size_t i = 0; i < sheet.size(); ++i)
            for (int y = 0; y < ol::kHeight; ++y)
                for (int x = 0; x < ol::kWidth; ++x)
                    image[std::size_t((int(i) / columns * (ol::kHeight + gap) + y) * w + int(i) % columns * (ol::kWidth + gap) + x)] = sheet[i].at(x, y) ? 255 : 0;
        std::ofstream f(argv[1], std::ios::binary);
        f << "P5 " << w << ' ' << h << " 255\n";
        f.write(reinterpret_cast<const char*>(image.data()), std::streamsize(image.size()));
    }
    std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
