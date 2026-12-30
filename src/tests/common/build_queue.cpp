// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "common/build_queue.h"

namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Common::BuildPriority;
using Common::BuildQueue;

/// Takes a while, and notes which were made in which order.
class SlowJob final : public Common::BuildJob {
public:
    struct Notes {
        void Add(const std::string& what) {
            std::scoped_lock lock{mutex};
            made.push_back(what);
        }
        std::size_t Count() {
            std::scoped_lock lock{mutex};
            return made.size();
        }
        std::mutex mutex;
        std::vector<std::string> made;
    };

    SlowJob(Notes& notes_, std::chrono::milliseconds time_, std::string name_ = {},
            const void* group_ = nullptr)
        : BuildJob{group_}, notes{notes_}, time{time_}, name{std::move(name_)} {}

    std::thread::id thread;

private:
    void Run() override {
        std::this_thread::sleep_for(time);
        thread = std::this_thread::get_id();
        notes.Add(name);
    }

    Notes& notes;
    std::chrono::milliseconds time;
    std::string name;
};

using Jobs = std::vector<std::unique_ptr<SlowJob>>;

Jobs MakeJobs(SlowJob::Notes& notes, std::size_t count, std::chrono::milliseconds time,
              const void* group = nullptr) {
    Jobs jobs;
    for (std::size_t i = 0; i < count; ++i) {
        jobs.push_back(std::make_unique<SlowJob>(notes, time, std::to_string(i), group));
    }
    return jobs;
}

void WaitUntil(auto&& is_so) {
    while (!is_so()) {
        std::this_thread::sleep_for(1ms);
    }
}

} // Anonymous namespace

TEST_CASE("BuildQueue: a job that is waited for does not wait for others", "[common]") {
    SlowJob::Notes notes;
    const Jobs jobs = MakeJobs(notes, 300, 20ms);
    BuildQueue queue{2, "Test"};
    for (const auto& job : jobs) {
        queue.Queue(*job, BuildPriority::Later);
    }
    std::this_thread::sleep_for(5ms);
    queue.WaitFor(*jobs.back());
    CHECK(jobs.back()->IsDone());
    // It was made here, beside those of the two workers.
    CHECK(jobs.back()->thread == std::this_thread::get_id());
    // Behind the others it would be the last one. A computer that is busy with more than this test
    // has some more of them ready by now, so this is far from what it should be.
    CHECK(notes.Count() < 150);
}

TEST_CASE("BuildQueue: what is wanted sooner goes first", "[common]") {
    SlowJob::Notes notes;
    Jobs jobs = MakeJobs(notes, 5, 0ms);
    std::atomic_bool has_begun{};
    std::atomic_bool goes_on{};
    BuildQueue queue{1, "Test"};
    queue.QueueTask([&] {
        has_begun = true;
        WaitUntil([&] { return goes_on.load(); });
    });
    WaitUntil([&] { return has_begun.load(); });
    for (const auto& job : jobs) {
        queue.Queue(*job, BuildPriority::Later);
    }
    queue.QueueTask([&] { notes.Add("task"); });
    queue.Queue(*jobs[4], BuildPriority::Now);
    queue.Queue(*jobs[3], BuildPriority::Soon);
    queue.Queue(*jobs[4], BuildPriority::Later); // Does not move it back
    queue.Queue(*jobs[2], BuildPriority::Soon);
    queue.Queue(*jobs[2], BuildPriority::Now);
    goes_on = true;
    WaitUntil([&] { return std::ranges::all_of(jobs, [](auto& job) { return job->IsDone(); }); });
    CHECK(notes.made == std::vector<std::string>{"4", "2", "3", "task", "0", "1"});

    // One that is done is not made again.
    queue.Queue(*jobs[0], BuildPriority::Now);
    queue.WaitFor(*jobs[0]);
    queue.CancelAll();
    CHECK(notes.Count() == 6);
}

TEST_CASE("BuildQueue: jobs of a group are canceled together", "[common]") {
    const int group = 0;
    SlowJob::Notes notes;
    SlowJob::Notes other_notes;
    const Jobs jobs = MakeJobs(notes, 300, 20ms, &group);
    const Jobs others = MakeJobs(other_notes, 3, 0ms);
    BuildQueue queue{2, "Test"};
    for (const auto& job : jobs) {
        queue.Queue(*job, BuildPriority::Later);
    }
    for (const auto& job : others) {
        queue.Queue(*job, BuildPriority::Later);
    }
    std::this_thread::sleep_for(5ms);
    const auto start = Clock::now();
    queue.CancelGroup(&group);
    // All of them take 3 s.
    CHECK(Clock::now() - start < 1500ms);
    const std::size_t made = notes.Count();
    CHECK(made < 150);
    CHECK(std::ranges::count_if(jobs, [](const auto& job) { return job->IsDone(); }) ==
          static_cast<int>(made));
    CHECK(
        std::ranges::all_of(jobs, [](const auto& job) { return job->IsDone() || job->IsIdle(); }));
    std::this_thread::sleep_for(60ms);
    CHECK(notes.Count() == made);

    // The others stay, and a canceled one can be queued again.
    for (const auto& job : others) {
        queue.WaitFor(*job);
    }
    CHECK(other_notes.Count() == 3);
    queue.Queue(*jobs[200], BuildPriority::Soon);
    WaitUntil([&] { return jobs[200]->IsDone(); });
    CHECK(notes.Count() == made + 1);
}

TEST_CASE("BuildQueue: nobody waits for ever for a job that was canceled", "[common]") {
    SlowJob::Notes notes;
    const Jobs jobs = MakeJobs(notes, 50, 5ms);
    BuildQueue queue{1, "Test"};
    for (const auto& job : jobs) {
        queue.Queue(*job, BuildPriority::Later);
    }
    queue.CancelAll();
    REQUIRE(jobs[49]->IsIdle());
    queue.WaitFor(*jobs[49]);
    CHECK(jobs[49]->IsDone());
}

TEST_CASE("BuildQueue: the end of a group is told once", "[common]") {
    const int group = 0;
    SlowJob::Notes notes;
    const Jobs jobs = MakeJobs(notes, 20, 2ms, &group);
    std::atomic_int whole{};
    std::atomic_int canceled{};
    const auto count = [&](bool are_done) { ++(are_done ? whole : canceled); };
    BuildQueue queue{2, "Test"};

    // At once if it has nothing to do
    queue.WhenGroupEnds(&group, count);
    queue.WaitTasks();
    CHECK(whole == 1);

    for (std::size_t i = 0; i < 10; ++i) {
        queue.Queue(*jobs[i], BuildPriority::Later);
    }
    queue.WhenGroupEnds(&group, count);
    std::atomic_bool stop{};
    CHECK(queue.WaitGroup(&group, Clock::now() + 10s, stop, [](std::size_t) {}));
    queue.WaitTasks();
    CHECK(whole == 2);

    for (std::size_t i = 10; i < 20; ++i) {
        queue.Queue(*jobs[i], BuildPriority::Later);
    }
    queue.WhenGroupEnds(&group, count);
    queue.CancelGroup(&group);
    queue.WaitTasks();
    CHECK(whole == 2);
    CHECK(canceled == 1);
    queue.CancelGroup(&group);
    queue.WaitTasks();
    CHECK(whole + canceled == 3);
}

TEST_CASE("BuildQueue: waiting for a group ends in time", "[common]") {
    // Ends once it was told twice that only one job is left, and that can only be this one
    struct LastJob final : Common::BuildJob {
        using BuildJob::BuildJob;
        void Run() override {
            const auto until = Clock::now() + 10s;
            while (told < 2 && Clock::now() < until) {
                std::this_thread::sleep_for(1ms);
            }
        }
        std::atomic_int told{};
    };

    const int long_group = 0;
    const int short_group = 0;
    SlowJob::Notes notes;
    const Jobs long_jobs = MakeJobs(notes, 500, 20ms, &long_group);
    const Jobs short_jobs = MakeJobs(notes, 20, 5ms, &short_group);
    LastJob last_job{&short_group};
    BuildQueue queue{2, "Test"};
    for (const auto& job : long_jobs) {
        queue.Queue(*job, BuildPriority::Later);
    }
    std::vector<std::size_t> reports;
    const auto report = [&](std::size_t left) {
        reports.push_back(left);
        last_job.told += left == 1;
    };
    std::atomic_bool stop{};

    // The time is over. All jobs would take 5 s.
    auto start = Clock::now();
    CHECK_FALSE(queue.WaitGroup(&long_group, start + 100ms, stop, report));
    CHECK(Clock::now() - start >= 100ms);
    CHECK(Clock::now() - start < 2s);

    // Someone wants to stop
    start = Clock::now();
    std::thread stopper{[&] {
        std::this_thread::sleep_for(50ms);
        stop = true;
    }};
    CHECK_FALSE(queue.WaitGroup(&long_group, start + 10s, stop, report));
    CHECK(Clock::now() - start < 2s);
    stopper.join();
    queue.CancelGroup(&long_group);

    // All are done. While the last one is made nothing changes, but it is told again and again.
    stop = false;
    reports.clear();
    queue.Queue(last_job, BuildPriority::Later);
    for (const auto& job : short_jobs) {
        queue.Queue(*job, BuildPriority::Later);
    }
    CHECK(queue.WaitGroup(&short_group, Clock::now() + 60s, stop, report));
    CHECK(last_job.IsDone());
    CHECK(std::ranges::all_of(short_jobs, [](const auto& job) { return job->IsDone(); }));
    CHECK(reports.back() == 0);
    CHECK(std::ranges::is_sorted(reports, std::ranges::greater{}));
    CHECK(std::ranges::count(reports, std::size_t{1}) >= 2);
}

TEST_CASE("BuildQueue: tasks are always done", "[common]") {
    std::atomic_int done{};
    {
        BuildQueue queue{2, "Test"};
        for (int i = 0; i < 20; ++i) {
            queue.QueueTask([&] {
                std::this_thread::sleep_for(1ms);
                ++done;
            });
        }
        queue.CancelAll();
        if (done > 10) {
            queue.WaitTasks();
        }
    }
    CHECK(done == 20);
}

TEST_CASE("BuildQueue: threads queue, wait and cancel in any order", "[common]") {
    // The numbers are not atomic, so that a sanitizer sees when one is read too early.
    struct Number final : Common::BuildJob {
        using BuildJob::BuildJob;
        void Run() override {
            ++made;
        }
        int made = 0;
    };

    BuildQueue queue{3, "Test"};
    std::atomic_int faults{};
    std::atomic_int ends_asked{};
    std::atomic_int ends_told{};
    const auto play = [&](u32 seed) {
        std::mt19937 random{seed};
        const auto until = Clock::now() + 400ms;
        while (Clock::now() < until) {
            const int group = 0;
            std::vector<std::unique_ptr<Number>> jobs;
            for (int i = 0; i < 30; ++i) {
                jobs.push_back(std::make_unique<Number>(&group));
            }
            for (int i = 0; i < 100; ++i) {
                Number& job = *jobs[random() % jobs.size()];
                switch (random() % 16) {
                case 0:
                    queue.CancelGroup(&group);
                    break;
                case 1:
                    ++ends_asked;
                    queue.WhenGroupEnds(&group, [&](bool) { ++ends_told; });
                    break;
                case 2:
                case 3:
                case 4:
                    queue.WaitFor(job);
                    faults += job.made != 1 ? 1 : 0;
                    break;
                default:
                    queue.Queue(job, static_cast<BuildPriority>(random() % 3));
                    break;
                }
                faults += job.IsDone() && job.made != 1 ? 1 : 0;
            }
            queue.CancelGroup(&group);
        }
    };
    std::thread first{play, 1};
    std::thread second{play, 2};
    first.join();
    second.join();
    queue.WaitTasks();
    CHECK(faults == 0);
    CHECK(ends_asked == ends_told);
}
