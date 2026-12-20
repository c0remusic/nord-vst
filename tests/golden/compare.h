#pragma once
// nd-matrix-1's golden comparison, shared by the fx tests: integer words must
// match exactly, float words to 5e-6 relative with a 1e-3 floor (1e-4 for the
// delay routines), a zero exponent field reading as zero (the SHARC's input
// stage).

#include <bit>
#include <cmath>
#include <cstdint>
#if defined(_M_X64) || defined(__x86_64__) || defined(__SSE__)
#include <xmmintrin.h>
#endif

namespace golden {

inline constexpr float kTolerance = 5.0e-6f;
// nd-matrix-1's LOOSE: f32 against the firmware's 40-bit registers, through a
// delay routine's feedback path (measured up to 2e-5 after three calls).
inline constexpr float kLoose = 1.0e-4f;

inline float value(std::uint32_t w) {
    return ((w >> 23) & 0xFF) == 0 ? 0.0f : std::bit_cast<float>(w);
}

inline bool close(std::uint32_t got, std::uint32_t want, float tolerance = kTolerance) {
    if (got == want) return true;
    const float a = value(got), b = value(want);
    return std::fabs(a - b) <= tolerance * std::fmax(std::fmax(std::fabs(a), std::fabs(b)), 1.0e-3f);
}

// DAZ and FTZ, as juce::ScopedNoDenormals sets them in the plugin.
inline void flushDenormals() {
#if defined(_M_X64) || defined(__x86_64__) || defined(__SSE__)
    _mm_setcsr(_mm_getcsr() | 0x8040);
#endif
}

} // namespace golden
