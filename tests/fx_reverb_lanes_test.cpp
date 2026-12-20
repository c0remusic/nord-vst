// SPRING in lanes (ticket 21): rvb::kLanes SPRINGs side by side on the lane
// machine give, lane by lane, the words of each Spring alone on the scalar
// machine. Three lanes, each fed its own noise:
//   - lane 0 loaded first (SPRING), lane 1 loaded 500 calls later while lane 0
//     runs (SPRING, its empty rings started at lane 0's positions), lane 2
//     loaded later still as Spring2 (VARIATION);
//   - amounts and colours set and moved at different calls;
//   - lane 1 left out of some calls (an idle chain), so it falls out of step
//     with the others and runs in its own group, then a reload puts it back.
// Every output word of every lane against its Spring alone: 0 off. The
// calibration swaps two lanes' frames on one call, which must show.
#include "fx/spring.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>
#include <xmmintrin.h>
#include <pmmintrin.h>

namespace fx = nordvst::fx;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

float next(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return 0.3f * (float(s >> 8) / 16777216.0f - 0.5f);
}

// Words of all lanes off their scalar Springs over `calls` calls; `swapAt`: the
// call on which lanes 0 and 2 trade frames (the calibration), -1 for none.
int wordsOff(int calls, int swapAt, int& compared) {
    constexpr int kUsed = 3;
    auto lanes = std::make_unique<fx::SpringLanes>();
    std::array<std::unique_ptr<fx::Spring>, kUsed> alone;
    for (auto& a : alone) a = std::make_unique<fx::Spring>();
    std::array<bool, kUsed> loaded{};
    std::array<std::uint32_t, kUsed> seed = {11u, 22u, 33u};
    int off = 0;
    compared = 0;
    const auto load = [&](int k, int type) {
        lanes->load(k, type);
        alone[std::size_t(k)]->load(type);
        loaded[std::size_t(k)] = true;
    };
    const auto amount = [&](int k, float send, float dry, bool settle) {
        lanes->setAmountWords(k, send, dry, settle);
        alone[std::size_t(k)]->setAmountWords(send, dry, settle);
    };
    const auto color = [&](int k, int type, int rvbColor) {
        lanes->setColor(k, type, rvbColor);
        alone[std::size_t(k)]->setColor(type, rvbColor);
    };
    for (int call = 0; call < calls; ++call) {
        if (call == 0) load(0, 0);
        if (call == 500) load(1, 0);
        if (call == 1200) load(2, 1);
        if (call == 900) amount(0, 0.7f, 0.4f, false);
        if (call == 1500) amount(2, 0.9f, 0.2f, true);
        if (call == 1000) color(0, 0, 1);
        if (call == 1800) color(2, 1, 2);
        if (call == 2200) color(0, 0, 0);
        if (call == 4000) load(1, 0);   // back in step with the others
        // lane 1 idle from 2500 to 3000: not run, frozen, then out of step
        const bool idle1 = call >= 2500 && call < 3000;
        float in[kUsed][8], out[kUsed][8];
        std::array<float*, fx::SpringLanes::kLanes> frames{};
        for (int k = 0; k < kUsed; ++k) {
            for (float& v : in[k]) v = next(seed[std::size_t(k)]);
            std::memcpy(out[k], in[k], sizeof in[k]);
            if (loaded[std::size_t(k)] && !(k == 1 && idle1)) frames[std::size_t(k)] = out[k];
        }
        if (call == swapAt) std::swap(frames[0], frames[2]);
        lanes->process(frames);
        for (int k = 0; k < kUsed; ++k) {
            if (!loaded[std::size_t(k)] || (k == 1 && idle1)) continue;
            alone[std::size_t(k)]->process(in[k]);
            for (int j = 0; j < 8; ++j) {
                std::uint32_t a, b;
                std::memcpy(&a, &in[k][j], 4);
                std::memcpy(&b, &out[k][j], 4);
                off += a != b;
                ++compared;
            }
        }
    }
    return off;
}

}  // namespace

int main() {
    _MM_SET_FLUSH_ZERO_MODE(_MM_FLUSH_ZERO_ON);
    _MM_SET_DENORMALS_ZERO_MODE(_MM_DENORMALS_ZERO_ON);
    std::printf("SPRING in lanes against each SPRING alone\n");
    int compared = 0, swappedCompared = 0;
    const int off = wordsOff(6000, -1, compared);
    const int swapped = wordsOff(6000, 2000, swappedCompared);
    std::printf("  %d of %d words off; two lanes' frames swapped on one call: %d off\n", off, compared, swapped);
    check(compared > 0 && off == 0, "every lane's words are its Spring's alone, joining, idle and reloaded lanes included");
    check(swapped > 0, "calibration: two lanes swapped on one call show");
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
