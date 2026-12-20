#pragma once
// The benches' clock, made repeatable (2026-12-02: one run read 40-56 % for ~4 % of code, and
// SUPER 0 read 4.5 % then 7.1 % on unchanged code). The timing thread is pinned to one logical
// CPU at the highest priority for the scope of a Pinned; rounds() throws a round away (caches,
// clocks), interleaves the cases, and returns each one's median with its spread, min and max.

#include <algorithm>
#include <vector>

#ifdef _WIN32
// kernel32's own declarations (windows.h: HANDLE GetCurrentThread(), DWORD_PTR
// SetThreadAffinityMask(HANDLE, DWORD_PTR), int GetThreadPriority(HANDLE), BOOL
// SetThreadPriority(HANDLE, int)), declared here as group_pool.h does, free of windows.h.
extern "C" __declspec(dllimport) void* __stdcall GetCurrentThread();
extern "C" __declspec(dllimport) unsigned long long __stdcall SetThreadAffinityMask(void* thread, unsigned long long mask);
extern "C" __declspec(dllimport) int __stdcall GetThreadPriority(void* thread);
extern "C" __declspec(dllimport) int __stdcall SetThreadPriority(void* thread, int priority);
#endif

namespace bench {

// This thread on logical CPU 4 (away from CPU 0's interrupts), THREAD_PRIORITY_HIGHEST, until
// the scope ends.
class Pinned {
public:
#ifdef _WIN32
    Pinned() : mask_(SetThreadAffinityMask(GetCurrentThread(), 1ull << 4)), priority_(GetThreadPriority(GetCurrentThread())) {
        SetThreadPriority(GetCurrentThread(), 2);
    }
    ~Pinned() {
        SetThreadPriority(GetCurrentThread(), priority_);
        if (mask_ != 0) SetThreadAffinityMask(GetCurrentThread(), mask_);
    }

private:
    unsigned long long mask_;
    int priority_;
#endif
};

struct Spread {
    double median, lo, hi;
};

// once(i) times one run of case i and returns its figure. A warm-up round, then `n` rounds
// over every case in turn: a slow spell of the machine (another process's burst) spreads over
// the cases instead of landing on all the runs of one. Each case's median, min and max.
template <class F>
std::vector<Spread> rounds(int cases, int n, F once) {
    std::vector<std::vector<double>> t(static_cast<std::size_t>(cases));
    for (int r = 0; r <= n; ++r)
        for (int i = 0; i < cases; ++i) {
            const double x = once(i);
            if (r > 0) t[std::size_t(i)].push_back(x);
        }
    std::vector<Spread> out;
    for (auto& v : t) {
        std::sort(v.begin(), v.end());
        out.push_back({v[v.size() / 2], v.front(), v.back()});
    }
    return out;
}

}  // namespace bench
