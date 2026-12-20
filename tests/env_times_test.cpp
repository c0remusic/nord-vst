// The times the envelopes' pages print (synth/env_times.h, the Stage 4's own strings) are the times the
// envelopes play (synth/adr.h on the firmware's rate tables), at every knob.

#include "synth/adr.h"
#include "synth/env_times.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace sy = nordvst::synth;

int failures = 0;
void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

constexpr double kPassRate = 44100.0 / 2.0;   // the envelope's: adr.h

double seconds(const std::string& printed) {
    return std::atof(printed.c_str()) * (printed.ends_with(" ms") ? 1e-3 : 1.0);
}

// The worst ratio of printed to played, either way: the attack from 0 to 1, the release from 1 to -40.6 dB.
double worstOff(const char* (*printed)(int), bool attack, int shift = 0) {
    double worst = 1.0;
    for (int knob = 0; knob < 128; ++knob) {
        sy::AmpAdr env;
        env.noteOn(attack ? std::clamp(knob + shift, 0, 127) : 0, 127, attack ? 0 : std::clamp(knob + shift, 0, 127));
        double passes = 0.0;   // in fractions: the shortest attack is 11
        if (attack) {
            env.pass(true);
            passes = 1.0 / env.y;
        } else {
            env.y = 1.0f;
            for (; env.y > 1.0f / 108.0f; ++passes) env.pass(false);
        }
        const double ratio = seconds(printed(knob)) / (passes / kPassRate);
        worst = std::max({worst, ratio, 1.0 / ratio});
    }
    return worst;
}

int main() {
    std::printf("Envelope times\n");
    const double attack = worstOff(sy::attackTime, true), release = worstOff(sy::releaseTime, false);
    std::printf("    printed against played, the worst of 128 knobs: attack x%.3f, release x%.3f\n", attack, release);
    check(attack < 1.06 && release < 1.06, "every time printed is the time played, to its two figures");
    check(worstOff(sy::attackTime, true, 1) > 1.06 && worstOff(sy::releaseTime, false, 1) > 1.06,
          "calibration: a table one knob off shows");

    bool same = true;
    for (int k = 0; k < 127; ++k) same = same && std::string(sy::decayTime(k)) == sy::releaseTime(k);
    check(same, "DECAY's times are RELEASE's, as their rates are");
    check(std::string(sy::decayTime(127)) == "Inf" && sy::rateIndexForKnob(127) == 63, "but at 127, where DECAY holds");
    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
