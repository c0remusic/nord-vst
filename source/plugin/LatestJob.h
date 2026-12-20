#pragma once

// One worker thread that runs the latest request and drops the ones it overtook.
//
// A request is two halves: `prepare` runs on the worker (the slow part: reading and decoding
// files), then `apply` is handed to `post`, which runs it on the thread that owns the state (the
// message thread, through juce::MessageManager::callAsync, in the plugin). A request made while
// another is waiting replaces it, so its `prepare` never runs; one made while another is being
// prepared lets that one finish, or stop early where it asks `overtaken`, and its `apply` is
// then skipped. Only the newest request's `apply` runs, and none runs once the LatestJob is gone.
//
// Framework-free so it is tested on its own (tests/latest_job_test.cpp): `post` is the seam.

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

namespace nordvst {

class LatestJob {
public:
    using Task = std::function<void()>;
    // `post(apply)` must run `apply` later on the owning thread, the one that destroys this.
    explicit LatestJob(std::function<void(Task)> post)
        : post_(std::move(post)), state_(std::make_shared<State>()), worker_([this] { run(); }) {}

    ~LatestJob() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
        }
        wake_.notify_one();
        worker_.join();   // waits out a `prepare` in progress
        state_->alive = false;   // a posted `apply` still queued finds this and does nothing
    }

    LatestJob(const LatestJob&) = delete;
    LatestJob& operator=(const LatestJob&) = delete;

    void request(Task prepare, Task apply) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pending_ = Job{std::move(prepare), std::move(apply), ++state_->latest};
        }
        wake_.notify_one();
    }

    // Whether a request has not applied yet (on the owning thread).
    [[nodiscard]] bool busy() const { return state_->applied != state_->latest; }

    // Whether the `prepare` running now is wasted work: a newer request came in, or the job is
    // going. A `prepare` may ask it between steps and stop early. Worker thread.
    [[nodiscard]] bool overtaken() {
        std::lock_guard<std::mutex> lock(mutex_);
        return stop_ || running_ != state_->latest;
    }

private:
    struct Job {
        Task prepare, apply;
        std::uint64_t generation = 0;
    };
    // What a posted `apply` reads when it runs: kept alive by the post, not by this object. Read
    // and written on the owning thread only, apart from `latest`, which request() bumps under the
    // mutex and the post compares on the owning thread, where request() is called too.
    struct State {
        bool alive = true;
        std::uint64_t latest = 0, applied = 0;
    };

    void run() {
        for (;;) {
            Job job;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock, [this] { return stop_ || pending_.prepare; });
                if (stop_) return;
                job = std::exchange(pending_, Job{});
                running_ = job.generation;
            }
            job.prepare();
            post_([state = state_, apply = std::move(job.apply), generation = job.generation] {
                if (!state->alive || generation != state->latest) return;   // overtaken, or gone
                state->applied = generation;
                apply();
            });
        }
    }

    std::function<void(Task)> post_;
    std::shared_ptr<State> state_;
    std::mutex mutex_;
    std::condition_variable wake_;
    Job pending_;
    bool stop_ = false;
    std::uint64_t running_ = 0;   // the generation being prepared
    std::thread worker_;   // last: started once everything it reads exists
};

}  // namespace nordvst
