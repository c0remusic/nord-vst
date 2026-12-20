// GroupPool (source/synth/group_pool.h) under stress: pools started and stopped at once (a worker
// that started after stop() used to wait forever, and join() with it: a hang seen once in twenty
// runs of analog_section_test, reproduced here on the second cycle before the fix), then many
// runs of short, uneven jobs, each checked to run exactly once. A watchdog ends the test with a
// failure if nothing moves for two seconds.
#include "synth/group_pool.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace s = nordvst::synth;

int main() {
    std::atomic<long long> lastProgress{0};
    std::atomic<bool> done{false};
    std::atomic<long long> runs{0};
    std::thread watchdog([&] {
        long long seen = -1;
        int stuck = 0;
        while (!done.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            const long long r = runs.load();
            if (r == seen) {
                if (++stuck == 10) {
                    std::printf("STUCK after %lld runs\n", r);
                    std::fflush(stdout);
                    std::_Exit(3);
                }
            } else {
                stuck = 0;
                seen = r;
            }
        }
    });
    // a pool started and stopped at once, as a section built and destroyed in a test
    for (int i = 0; i < 5000; ++i) {
        s::GroupPool pool;
        pool.start(2);
        runs.fetch_add(1);
    }
    std::printf("start / stop: %lld\n", runs.load());
    std::fflush(stdout);
    for (int cycle = 0; cycle < 6; ++cycle) {
        s::GroupPool pool;
        pool.start(1 + cycle % 3);
        struct Ctx {
            std::atomic<int> hits[8];
            int spin;
        } ctx{};
        for (int run = 0; run < 20000; ++run) {
            const int n = 2 + run % 5;
            ctx.spin = (run * 7919) % 200;
            for (auto& h : ctx.hits) h.store(0);
            pool.run(n, [](void* p, int i) {
                auto& c = *static_cast<Ctx*>(p);
                volatile int x = 0;
                for (int k = 0; k < c.spin; ++k) x = x + k;
                c.hits[i].fetch_add(1);
            }, &ctx);
            for (int i = 0; i < n; ++i)
                if (ctx.hits[i].load() != 1) {
                    std::printf("job %d ran %d times (run %d)\n", i, ctx.hits[i].load(), run);
                    return 2;
                }
            runs.fetch_add(1);
        }
    }
    done.store(true);
    watchdog.join();
    std::printf("ok: %lld runs\n", runs.load());
    return 0;
}
