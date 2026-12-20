// LatestJob runs the newest request and drops the ones it overtook (source/plugin/LatestJob.h).
//
// The test owns the "message thread": `post` queues each apply, and the test drains the queue
// itself, so what runs and in what order is decided here and not by a scheduler.

#include "../source/plugin/LatestJob.h"

#include <atomic>
#include <chrono>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    std::cerr << "  FAIL  " << what << '\n';
    ++failures;
}

// The applies the worker posted, run by the test when it drains them.
struct Queue {
    std::mutex mutex;
    std::vector<nordvst::LatestJob::Task> tasks;
    void post(nordvst::LatestJob::Task t) {
        std::lock_guard<std::mutex> lock(mutex);
        tasks.push_back(std::move(t));
    }
    std::size_t size() {
        std::lock_guard<std::mutex> lock(mutex);
        return tasks.size();
    }
    void drain() {
        std::vector<nordvst::LatestJob::Task> now;
        {
            std::lock_guard<std::mutex> lock(mutex);
            now.swap(tasks);
        }
        for (auto& t : now) t();
    }
    // Waits until `n` applies are queued, or a second has gone.
    bool waitFor(std::size_t n) {
        for (int i = 0; i < 1000 && size() < n; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return size() >= n;
    }
};

}  // namespace

int main() {
    // --- one request: prepared off the caller, applied through post ---
    {
        Queue queue;
        nordvst::LatestJob job([&](nordvst::LatestJob::Task t) { queue.post(std::move(t)); });
        std::thread::id preparedOn;
        bool applied = false;
        job.request([&] { preparedOn = std::this_thread::get_id(); }, [&] { applied = true; });
        check(job.busy(), "a request not yet applied is busy");
        check(queue.waitFor(1), "the prepared request posts its apply");
        check(!applied, "and nothing applies before the owner runs the post");
        queue.drain();
        check(applied, "the apply runs when the owner drains");
        check(preparedOn != std::this_thread::get_id(), "the prepare ran on the worker, not the caller");
        check(!job.busy(), "and once applied it is not busy");
    }

    // --- the latest wins ---
    // A is being prepared (held on a gate) while B then C come in: B is replaced before it is
    // prepared, A finishes but its apply is skipped, C is prepared and applied. Known-bad, without
    // the generation check A applies too; without the replacing slot B is prepared.
    {
        Queue queue;
        nordvst::LatestJob job([&](nordvst::LatestJob::Task t) { queue.post(std::move(t)); });
        std::atomic<bool> inA{false}, release{false};
        std::vector<std::string> prepared, applied;
        std::mutex preparedMutex;
        const auto note = [&](const char* name) {
            std::lock_guard<std::mutex> lock(preparedMutex);
            prepared.emplace_back(name);
        };
        job.request(
            [&] {
                note("A");
                inA = true;
                while (!release) std::this_thread::yield();
            },
            [&] { applied.emplace_back("A"); });
        while (!inA) std::this_thread::yield();
        job.request([&] { note("B"); }, [&] { applied.emplace_back("B"); });
        job.request([&] { note("C"); }, [&] { applied.emplace_back("C"); });
        release = true;
        check(queue.waitFor(2), "A's and C's applies are posted");
        queue.drain();
        {
            std::lock_guard<std::mutex> lock(preparedMutex);
            check(prepared == std::vector<std::string>{"A", "C"}, "B, replaced while it waited, is never prepared");
        }
        check(applied == std::vector<std::string>{"C"}, "only the newest request applies");
        check(!job.busy(), "and the job is idle after it");
    }

    // --- a prepare learns it was overtaken ---
    // A asks `overtaken` while it runs: false alone, true once B comes in. Known-bad, a job that
    // never says so leaves A spinning until its deadline.
    {
        Queue queue;
        nordvst::LatestJob job([&](nordvst::LatestJob::Task t) { queue.post(std::move(t)); });
        std::atomic<bool> inA{false}, aloneSaidNo{false}, sawIt{false};
        job.request(
            [&] {
                aloneSaidNo = !job.overtaken();
                inA = true;
                const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                while (!job.overtaken() && std::chrono::steady_clock::now() < until) std::this_thread::yield();
                sawIt = job.overtaken();
            },
            [] {});
        while (!inA) std::this_thread::yield();
        job.request([] {}, [] {});
        check(queue.waitFor(2), "both applies are posted");
        check(aloneSaidNo, "a prepare running alone is not overtaken");
        check(sawIt, "a prepare learns a newer request overtook it");
    }

    // --- nothing applies once the job is gone ---
    {
        Queue queue;
        bool applied = false;
        {
            nordvst::LatestJob job([&](nordvst::LatestJob::Task t) { queue.post(std::move(t)); });
            job.request([] {}, [&] { applied = true; });
            check(queue.waitFor(1), "the apply is posted");
        }
        queue.drain();   // the post outlives the job: it must find it gone
        check(!applied, "an apply posted before the job went does not run after");
    }

    std::cout << (failures == 0 ? "latest_job: ok\n" : "latest_job: FAILED\n");
    return failures == 0 ? 0 : 1;
}
