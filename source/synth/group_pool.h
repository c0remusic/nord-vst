#pragma once
// A small pool of worker threads for the ANALOG section's voice groups (performance, the
// user's request 2026-11-30: "what does not change the sound"). run(n, job) runs job(0) ..
// job(n - 1) on the workers and on the calling thread, and returns when all are done. Jobs are
// taken from a shared counter, so the caller never waits on a worker that has not started: a
// worker that wakes late finds the work already taken, and the call costs no more than doing it
// alone, except for a job a worker is still running. A job is claimed on one word holding the
// run's number, its job count and the next index, so a worker late from an earlier run can claim
// nothing of a later one.
//
// No allocation and no lock on the audio path: the job is a function pointer and a context, the
// hand-off atomics (C++20 wait / notify). A worker runs each job in the caller's floating-point
// mode (MXCSR: the host's FTZ / DAZ), so a group gives the same words on any thread. The workers run at time-critical priority on Windows, as
// the host's audio thread does, so a job they hold is not preempted by ordinary threads.

#include <immintrin.h>

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

#ifdef _WIN32
// kernel32's own declarations (windows.h: BOOL WINAPI SetThreadPriority(HANDLE, int)), declared
// here so the plugin's headers stay free of windows.h.
extern "C" __declspec(dllimport) int __stdcall SetThreadPriority(void* thread, int priority);
#endif

namespace nordvst::synth {

class GroupPool {
public:
    GroupPool() = default;
    GroupPool(const GroupPool&) = delete;
    GroupPool& operator=(const GroupPool&) = delete;
    ~GroupPool() { stop(); }

    // `workers` threads besides the caller (0: run() does everything on the caller). Allocates
    // and starts threads: not on the audio thread.
    void start(int workers) {
        stop();
        quit_.store(false);
        for (int w = 0; w < workers; ++w) {
            threads_.emplace_back([this] { loop(); });
#ifdef _WIN32
            SetThreadPriority(threads_.back().native_handle(), 15);   // THREAD_PRIORITY_TIME_CRITICAL
#endif
        }
    }

    void stop() {
        if (threads_.empty()) return;
        quit_.store(true);
        generation_.fetch_add(1);
        generation_.notify_all();
        for (auto& t : threads_) t.join();
        threads_.clear();
    }

    int workers() const { return int(threads_.size()); }

    // job(ctx, i) for every i in [0, n), on the workers and this thread; returns when all ran.
    void run(int n, void (*job)(void*, int), void* ctx) {
        if (threads_.empty() || n < 2 || n > 255) {
            for (int i = 0; i < n; ++i) job(ctx, i);
            return;
        }
        job_ = job;
        ctx_ = ctx;
        csr_ = _mm_getcsr();
        pending_.store(n);
        ++run_;
        claim_.store(run_ << 40 | std::uint64_t(n) << 32, std::memory_order_release);
        generation_.fetch_add(1, std::memory_order_release);
        generation_.notify_all();
        work();
        // the jobs a worker took and still runs
        for (int left = pending_.load(std::memory_order_acquire); left != 0; left = pending_.load(std::memory_order_acquire))
            pending_.wait(left, std::memory_order_acquire);
    }

private:
    // Claims and runs jobs of the current run until none is left. A claim that succeeds with
    // index < count keeps the run open (pending > 0), so job_ and ctx_ are that run's.
    void work() {
        std::uint64_t v = claim_.load(std::memory_order_acquire);
        for (;;) {
            const std::uint32_t i = std::uint32_t(v), n = std::uint32_t(v >> 32) & 0xFFu;
            if (i >= n) return;
            if (!claim_.compare_exchange_weak(v, v + 1, std::memory_order_acq_rel, std::memory_order_acquire))
                continue;
            if (_mm_getcsr() != csr_) _mm_setcsr(csr_);
            job_(ctx_, int(i));
            if (pending_.fetch_sub(1, std::memory_order_acq_rel) == 1) pending_.notify_all();
            v = claim_.load(std::memory_order_acquire);
        }
    }

    // quit_ is read after each load of the generation and before each wait: stop() sets quit_
    // before it moves the generation, so a worker that starts after stop() (its first load
    // already the moved value, no change left to wait for) sees quit_ and leaves.
    void loop() {
        for (std::uint64_t seen = generation_.load(std::memory_order_acquire);;
             seen = generation_.load(std::memory_order_acquire)) {
            if (quit_.load()) return;
            work();
            generation_.wait(seen, std::memory_order_acquire);
        }
    }

    std::vector<std::thread> threads_;
    std::atomic<std::uint64_t> generation_{0};
    std::atomic<std::uint64_t> claim_{0};   // run << 40 | count << 32 | next index
    std::atomic<int> pending_{0};
    std::atomic<bool> quit_{false};
    std::uint64_t run_ = 0;
    void (*job_)(void*, int) = nullptr;
    void* ctx_ = nullptr;
    unsigned csr_ = 0;   // the caller's MXCSR
};

}  // namespace nordvst::synth
