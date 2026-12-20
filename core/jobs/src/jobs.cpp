#include <rmlui_visual/jobs.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace rmlui_visual {
namespace detail {

struct JobState {
    mutable std::mutex mutex;
    std::condition_variable done;
    std::uint64_t id = 0;
    double fraction = 0;
    std::string phase;
    bool running = false, finished = false;
    std::atomic<bool> cancel{false};
};

bool cancelled(const JobState& state) { return state.cancel.load(); }

std::shared_ptr<JobState> make_state() { return std::make_shared<JobState>(); }

}

void JobProgress::report(double fraction, std::string phase) {
    std::lock_guard<std::mutex> lock(state_->mutex);
    state_->fraction = std::isnan(fraction) ? 0.0 : std::clamp(fraction, 0.0, 1.0);
    state_->phase = std::move(phase);
}

bool JobProgress::cancelled() const { return state_->cancel.load(); }

std::uint64_t JobHandle::id() const { return state_ ? state_->id : 0; }

void JobHandle::cancel() {
    if (state_) state_->cancel = true;
}

JobStatus JobHandle::status() const {
    if (!state_) return {};
    std::lock_guard<std::mutex> lock(state_->mutex);
    return {state_->fraction, state_->phase, state_->running, state_->cancel.load()};
}

bool JobHandle::finished() const {
    if (!state_) return false;
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->finished;
}

void JobHandle::wait() const {
    if (!state_) return;
    std::unique_lock<std::mutex> lock(state_->mutex);
    state_->done.wait(lock, [&] { return state_->finished; });
}

namespace {

struct Job {
    std::shared_ptr<detail::JobState> state;
    std::function<void()> run, complete, on_ready;
};

}

struct JobSystem::Impl {
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Job> pending;
    std::vector<Job> ready;
    std::vector<std::shared_ptr<detail::JobState>> live;
    std::vector<std::thread> threads;
    // Shared so a worker can call the callback outside the lock while set_wake() replaces it.
    std::shared_ptr<const std::function<void()>> on_ready;
    std::uint64_t next_id = 1;
    bool stopping = false;

    void work() {
        for (;;) {
            Job job;
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait(lock, [&] { return stopping || !pending.empty(); });
                if (stopping) return;
                job = std::move(pending.front());
                pending.pop_front();
            }
            {
                std::lock_guard<std::mutex> lock(job.state->mutex);
                job.state->running = true;
            }
            job.run();
            job.run = {};
            // The completion is queued and the host woken before finished is set, so wait() then drain() always
            // sees it.
            auto state = std::move(job.state);
            auto job_notify = std::move(job.on_ready);
            std::shared_ptr<const std::function<void()>> notify;
            bool notify_job;
            {
                std::lock_guard<std::mutex> lock(mutex);
                live.erase(std::remove(live.begin(), live.end(), state), live.end());
                ready.push_back({state, {}, std::move(job.complete), {}});
                if (!stopping) notify = on_ready;
                notify_job = !stopping;
            }
            if (notify) (*notify)();
            if (notify_job && job_notify) job_notify();
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                state->running = false;
                state->finished = true;
            }
            state->done.notify_all();
        }
    }
};

JobSystem::JobSystem(unsigned workers) : impl_(std::make_unique<Impl>()) {
    if (!workers) {
        const unsigned hardware = std::thread::hardware_concurrency();
        workers = hardware > 2 ? hardware - 1 : 1;
    }
    for (unsigned index = 0; index < workers; ++index) impl_->threads.emplace_back([this] { impl_->work(); });
}

JobSystem::~JobSystem() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->stopping = true;
        for (auto& state : impl_->live) state->cancel = true;
    }
    impl_->wake.notify_all();
    for (auto& thread : impl_->threads) thread.join();
    // Jobs that never started will not run, so release anyone waiting on them.
    for (auto& job : impl_->pending) {
        {
            std::lock_guard<std::mutex> lock(job.state->mutex);
            job.state->finished = true;
        }
        job.state->done.notify_all();
    }
}

void JobSystem::enqueue(std::shared_ptr<detail::JobState> state, std::function<void()> run,
        std::function<void()> complete, std::function<void()> on_ready) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        state->id = impl_->next_id++;
        impl_->live.push_back(state);
        impl_->pending.push_back({std::move(state), std::move(run), std::move(complete), std::move(on_ready)});
    }
    impl_->wake.notify_one();
}

void JobSystem::set_wake(std::function<void()> wake) {
    auto callback = wake ? std::make_shared<const std::function<void()>>(std::move(wake)) : nullptr;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->on_ready.swap(callback);
}

std::size_t JobSystem::drain() {
    std::vector<Job> batch;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        batch.swap(impl_->ready);
    }
    for (auto& job : batch) job.complete();
    return batch.size();
}

}
