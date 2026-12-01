#include "check.hpp"

#include <rmlui_visual/jobs.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace rmlui_visual;

namespace {

struct Latch {
    std::mutex mutex;
    std::condition_variable changed;
    bool open = false;

    void release() {
        { std::lock_guard<std::mutex> lock(mutex); open = true; }
        changed.notify_all();
    }
    void wait() {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock, [&] { return open; });
    }
};

// Like a Document: it moves into place but cannot be copied or assigned.
struct MoveOnly {
    explicit MoveOnly(int number) : number(number) {}
    MoveOnly(MoveOnly&&) = default;
    MoveOnly(const MoveOnly&) = delete;
    MoveOnly& operator=(MoveOnly&&) = delete;
    MoveOnly& operator=(const MoveOnly&) = delete;
    int number;
};

void completion_runs_only_in_drain() {
    JobSystem jobs{1};
    std::optional<int> got;
    auto handle = jobs.submit<int>([](JobProgress&) { return 7; },
        [&](JobResult<int> result) { got = result.value; });
    handle.wait();
    check(!got, "completion ran before drain");
    check(jobs.drain() == 1, "drain did not report one completion");
    check(got && *got == 7, "completion value is not 7");
    check(jobs.drain() == 0, "completion delivered twice");
}

void progress_is_visible() {
    JobSystem jobs{1};
    Latch reported, release;
    auto handle = jobs.submit<int>([&](JobProgress& progress) {
        progress.report(0.5, "half");
        reported.release();
        release.wait();
        return 1;
    }, [](JobResult<int>) {});
    reported.wait();
    const auto status = handle.status();
    check(status.fraction == 0.5 && status.phase == "half", "progress is not visible");
    check(status.running && !handle.finished(), "a blocked job is not running");
    release.release();
    handle.wait();
    check(handle.finished(), "job did not finish");
    jobs.drain();
}

void work_exception_becomes_error() {
    JobSystem jobs{1};
    std::string error;
    bool has_value = true;
    auto handle = jobs.submit<int>([](JobProgress&) -> int { throw std::runtime_error("bad"); },
        [&](JobResult<int> result) { error = result.error; has_value = result.value.has_value(); });
    handle.wait();
    jobs.drain();
    check(error == "bad", "the exception message is not the error");
    check(!has_value, "a failed job has a value");
}

void cancel_before_start_or_during() {
    JobSystem jobs{1};
    Latch started;
    bool cancelled = false, has_value = true;
    auto handle = jobs.submit<int>([&](JobProgress& progress) {
        started.release();
        while (!progress.cancelled()) std::this_thread::yield();
        return 3;
    }, [&](JobResult<int> result) { cancelled = result.cancelled; has_value = result.value.has_value(); });
    started.wait();
    handle.cancel();
    handle.wait();
    jobs.drain();
    check(cancelled && !has_value, "a job cancelled while running is not reported as cancelled");

    // A job queued behind a blocked one is cancelled before it starts.
    Latch release;
    auto blocker = jobs.submit<int>([&](JobProgress&) { release.wait(); return 0; }, [](JobResult<int>) {});
    bool ran = false;
    cancelled = false;
    has_value = true;
    auto queued = jobs.submit<int>([&](JobProgress&) { ran = true; return 4; },
        [&](JobResult<int> result) { cancelled = result.cancelled; has_value = result.value.has_value(); });
    queued.cancel();
    release.release();
    queued.wait();
    blocker.wait();
    check(jobs.drain() == 2, "both completions were not drained");
    check(!ran && cancelled && !has_value, "a job cancelled before it started ran or has a value");
}

void cancel_after_finish_reports_cancelled() {
    JobSystem jobs{1};
    bool cancelled = false, has_value = true;
    auto handle = jobs.submit<int>([](JobProgress&) { return 9; },
        [&](JobResult<int> result) { cancelled = result.cancelled; has_value = result.value.has_value(); });
    handle.wait();
    handle.cancel();
    jobs.drain();
    check(cancelled && !has_value, "a cancelled finished job delivered a stale value");
}

void completion_can_submit() {
    JobSystem jobs{1};
    std::optional<JobHandle> second;
    int second_value = 0;
    jobs.submit<int>([](JobProgress&) { return 1; }, [&](JobResult<int>) {
        second = jobs.submit<int>([](JobProgress&) { return 2; },
            [&](JobResult<int> result) { second_value = *result.value; });
    });
    while (jobs.drain() == 0) std::this_thread::yield();   // the first completion is ready once its job ran
    check(second.has_value(), "the first completion did not submit");
    second->wait();
    check(jobs.drain() == 1, "the second completion was not delivered by a later drain");
    check(second_value == 2, "the second value is not 2");
}

void destructor_cancels_and_joins() {
    Latch started;
    bool completed = false;
    {
        JobSystem jobs{1};
        jobs.submit<int>([&](JobProgress& progress) {
            started.release();
            while (!progress.cancelled()) std::this_thread::yield();
            return 0;
        }, [&](JobResult<int>) { completed = true; });
        started.wait();
    }
    check(!completed, "a completion ran after the system was destroyed");
}

void destroying_the_system_releases_waiters() {
    Latch started;
    bool ran = false, completed = false;
    JobHandle pending;
    {
        JobSystem jobs{1};
        jobs.submit<int>([&](JobProgress& progress) {
            started.release();
            while (!progress.cancelled()) std::this_thread::yield();
            return 0;
        }, [](JobResult<int>) {});
        started.wait();
        pending = jobs.submit<int>([&](JobProgress&) { ran = true; return 1; },
            [&](JobResult<int>) { completed = true; });
    }
    // The wait runs on its own thread so a hang fails the check instead of blocking the test.
    auto released = std::make_shared<std::promise<void>>();
    auto done = released->get_future();
    std::thread([pending, released] { pending.wait(); released->set_value(); }).detach();
    check(done.wait_for(std::chrono::seconds(10)) == std::future_status::ready,
        "wait() on a job pending at destruction never returned");
    check(pending.finished() && pending.status().cancelled, "a pending job is not finished and cancelled");
    check(!ran && !completed, "a job pending at destruction ran or completed");
}

void unassignable_result_is_delivered() {
    JobSystem jobs{1};
    std::optional<int> got;
    auto handle = jobs.submit<MoveOnly>([](JobProgress&) { return MoveOnly(11); },
        [&](JobResult<MoveOnly> result) { if (result.value) got = result.value->number; });
    handle.wait();
    check(jobs.drain() == 1, "drain did not deliver the move-only result");
    check(got && *got == 11, "a move-only, unassignable result did not reach on_complete");
}

void wake_runs_once_per_ready_completion() {
    std::atomic<int> wakes{0};
    JobSystem jobs{2};
    jobs.set_wake([&] { ++wakes; });
    std::vector<JobHandle> handles;
    for (int index = 0; index < 3; ++index)
        handles.push_back(jobs.submit<int>([index](JobProgress&) { return index; }, [](JobResult<int>) {}));
    for (const auto& handle : handles) handle.wait();
    check(wakes == 3, "wake did not run once per ready completion before drain");
    check(jobs.drain() == 3, "drain did not deliver three completions");
    check(wakes == 3, "drain called wake");
}

void wake_follows_the_queued_completion_outside_the_lock() {
    Latch woken, resume;
    JobSystem jobs{1};
    jobs.set_wake([&] { woken.release(); resume.wait(); });
    auto handle = jobs.submit<int>([](JobProgress&) { return 1; }, [](JobResult<int>) {});
    woken.wait();
    // drain() runs on its own thread so a wake called under the system's lock fails the check instead of hanging.
    auto drained = std::async(std::launch::async, [&] { return jobs.drain(); });
    const bool returned = drained.wait_for(std::chrono::seconds(10)) == std::future_status::ready;
    resume.release();
    const auto count = drained.get();
    handle.wait();
    check(returned, "drain() blocked while the wake callback ran, so wake held the system's lock");
    check(count == 1, "the wake callback ran before its completion was queued");
}

void no_wake_after_destruction() {
    Latch started;
    auto wakes = std::make_shared<std::atomic<int>>(0);
    bool ran = false;
    {
        JobSystem jobs{1};
        jobs.set_wake([wakes] { ++*wakes; });
        jobs.submit<int>([&](JobProgress& progress) {
            started.release();
            while (!progress.cancelled()) std::this_thread::yield();
            return 0;
        }, [](JobResult<int>) {});
        started.wait();
        jobs.submit<int>([&](JobProgress&) { ran = true; return 1; }, [](JobResult<int>) {});
    }
    check(wakes.use_count() == 1, "the destroyed system still holds its wake callback");
    check(*wakes == 0 && !ran, "a job cancelled or pending at destruction woke the host");
}

}

int main() {
    return run_cases("jobs_test.cpp", {
        {"completion_runs_only_in_drain", completion_runs_only_in_drain},
        {"progress_is_visible", progress_is_visible},
        {"work_exception_becomes_error", work_exception_becomes_error},
        {"cancel_before_start_or_during", cancel_before_start_or_during},
        {"cancel_after_finish_reports_cancelled", cancel_after_finish_reports_cancelled},
        {"completion_can_submit", completion_can_submit},
        {"destructor_cancels_and_joins", destructor_cancels_and_joins},
        {"destroying_the_system_releases_waiters", destroying_the_system_releases_waiters},
        {"unassignable_result_is_delivered", unassignable_result_is_delivered},
        {"wake_runs_once_per_ready_completion", wake_runs_once_per_ready_completion},
        {"wake_follows_the_queued_completion_outside_the_lock", wake_follows_the_queued_completion_outside_the_lock},
        {"no_wake_after_destruction", no_wake_after_destruction},
    });
}
