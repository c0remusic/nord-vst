#pragma once
// The float functions of <cmath>, the same words on every platform: each computed in double and
// rounded once to float. A platform's float libm is its own (Apple's sinf / exp2f / tanf leave the
// correctly rounded float on a few inputs in a hundred where the UCRT's does not, and the goldens
// hold the UCRT's words, which are the correctly rounded ones); the double functions are within
// an ulp of the exact value on both, 29 bits under a float's, so the rounding to float is the
// correctly rounded one but on inputs a hair from a float tie (synth_filters_test holds cutoffR
// to its words this way).

#include <cmath>

namespace nordvst::crm {

inline float exp2(float x) { return float(std::exp2(double(x))); }
inline float exp(float x) { return float(std::exp(double(x))); }
inline float log(float x) { return float(std::log(double(x))); }
inline float sin(float x) { return float(std::sin(double(x))); }
inline float cos(float x) { return float(std::cos(double(x))); }
inline float tan(float x) { return float(std::tan(double(x))); }
inline float tanh(float x) { return float(std::tanh(double(x))); }

}  // namespace nordvst::crm
