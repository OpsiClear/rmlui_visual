#pragma once

#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace rmlui_visual {

struct JobStatus {
    double fraction = 0;
    std::string phase;
    bool running = false, cancelled = false;
};

namespace detail {
struct JobState;
bool cancelled(const JobState& state);
std::shared_ptr<JobState> make_state();
}

// Handed to the work function on a worker thread.
class JobProgress {
public:
    explicit JobProgress(detail::JobState& state) : state_(&state) {}
    void report(double fraction, std::string phase);   // fraction is clamped to [0, 1]
    bool cancelled() const;

private:
    detail::JobState* state_;
};

class JobHandle {
public:
    JobHandle() = default;
    explicit JobHandle(std::shared_ptr<detail::JobState> state) : state_(std::move(state)) {}
    std::uint64_t id() const;
    void cancel();
    JobStatus status() const;
    bool finished() const;   // the work function returned or threw
    void wait() const;       // blocks until finished(); does not run completions

private:
    std::shared_ptr<detail::JobState> state_;
};

template <class T>
struct JobResult {
    std::optional<T> value;
    std::string error;
    bool cancelled = false;
};

class JobSystem {
public:
    explicit JobSystem(unsigned workers = 0);   // 0 = max(1, hardware_concurrency() - 1)
    ~JobSystem();                               // cancels, joins; never runs pending completions
    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;

    // Work runs on a worker thread and must not touch the document, RmlUi or the GPU. on_complete runs
    // inside drain(). A job cancelled before its completion is drained is delivered as cancelled.
    // The optional per-job wake follows set_wake() threading rules and runs after queuing the completion.
    template <class T>
    JobHandle submit(std::function<T(JobProgress&)> work, std::function<void(JobResult<T>)> on_complete,
            std::function<void()> on_ready = {}) {
        auto state = detail::make_state();
        auto value = std::make_shared<std::optional<T>>();
        auto error = std::make_shared<std::string>();
        auto run = [work = std::move(work), state, value, error]() {
            JobProgress progress(*state);
            if (progress.cancelled()) return;
            try {
                value->emplace(work(progress));
            } catch (const std::exception& failure) {
                *error = failure.what();
            } catch (...) {
                *error = "unknown error";
            }
        };
        auto complete = [on_complete = std::move(on_complete), state, value, error]() {
            JobResult<T> result;
            result.cancelled = detail::cancelled(*state);
            result.error = std::move(*error);
            // Built in place, so a result type that moves but cannot be assigned works.
            if (!result.cancelled && *value) result.value.emplace(std::move(**value));
            if (on_complete) on_complete(std::move(result));
        };
        enqueue(state, std::move(run), std::move(complete), std::move(on_ready));
        return JobHandle(std::move(state));
    }

    std::size_t drain();   // runs ready completions on the calling thread; returns the count

    // Runs on a worker thread each time a completion becomes ready for drain(). Set it before the first submit.
    // It must be thread-safe and quick, such as glfwPostEmptyEvent.
    // It must not block or wait on jobs. It runs with no JobSystem lock held, after the completion is queued and
    // before the job's wait() returns. Replacing or clearing it while jobs run is safe, but each worker may call a
    // replaced callback once more. State a callback captures, a replaced one included, must outlive the JobSystem.
    // A job that finishes after the destructor has begun does not call it, and the destructor returns only after
    // every call in progress has returned. An exception from it terminates.
    void set_wake(std::function<void()> wake);

private:
    void enqueue(std::shared_ptr<detail::JobState> state, std::function<void()> run, std::function<void()> complete,
        std::function<void()> on_ready);

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
