// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <utility>
#include "common/assert.h"
#include "common/build_queue.h"
#include "common/thread.h"

namespace Common {

BuildJob::~BuildJob() {
    const State last = state.load(std::memory_order_acquire);
    ASSERT_MSG(last == State::Idle || last == State::Done,
               "A job was destroyed while a queue still had it");
}

BuildQueue::BuildQueue(std::size_t num_workers, std::string name_) : name{std::move(name_)} {
    workers.reserve(num_workers);
    for (std::size_t i = 0; i < num_workers; ++i) {
        workers.emplace_back([this] { Work(); });
    }
}

BuildQueue::~BuildQueue() {
    CancelAll();
    {
        std::scoped_lock lock{mutex};
        is_closing = true;
    }
    work_there.notify_all();
    for (std::thread& worker : workers) {
        worker.join();
    }
}

void BuildQueue::Queue(BuildJob& job, BuildPriority priority) {
    std::scoped_lock lock{mutex};
    switch (job.state.load(std::memory_order_relaxed)) {
    case BuildJob::State::Idle:
        job.state.store(BuildJob::State::Waiting, std::memory_order_relaxed);
        ++groups[job.group].left;
        break;
    case BuildJob::State::Waiting:
        if (priority >= job.priority) {
            return;
        }
        std::erase(waiting[static_cast<std::size_t>(job.priority)], &job);
        break;
    default:
        return;
    }
    job.priority = priority;
    waiting[static_cast<std::size_t>(priority)].push_back(&job);
    work_there.notify_one();
}

void BuildQueue::WaitFor(BuildJob& job) {
    std::unique_lock lock{mutex};
    switch (job.state.load(std::memory_order_relaxed)) {
    case BuildJob::State::Idle:
        ++groups[job.group].left;
        RunJob(lock, job);
        break;
    case BuildJob::State::Waiting:
        std::erase(waiting[static_cast<std::size_t>(job.priority)], &job);
        RunJob(lock, job);
        break;
    default:
        work_ended.wait(lock, [&job] { return job.IsDone(); });
        break;
    }
}

void BuildQueue::CancelGroup(const void* group) {
    Cancel(group);
}

void BuildQueue::CancelAll() {
    Cancel(std::nullopt);
}

void BuildQueue::Cancel(std::optional<const void*> group) {
    std::unique_lock lock{mutex};
    for (auto& line : waiting) {
        std::erase_if(line, [&](BuildJob* job) {
            if (group && job->group != *group) {
                return false;
            }
            job->state.store(BuildJob::State::Idle, std::memory_order_release);
            groups[job->group].was_canceled = true;
            LeaveGroup(job->group);
            return true;
        });
    }
    work_ended.notify_all();
    work_ended.wait(lock, [&] { return group ? !groups.contains(*group) : groups.empty(); });
}

bool BuildQueue::WaitGroup(const void* group, std::chrono::steady_clock::time_point until,
                           const std::atomic_bool& stop,
                           const std::function<void(std::size_t left)>& report) {
    using namespace std::chrono_literals;
    std::unique_lock lock{mutex};
    const auto count = [&] {
        const auto found = groups.find(group);
        return found == groups.end() ? 0 : found->second.left;
    };
    const auto wait = [&](std::chrono::milliseconds time, auto&& is_over) {
        work_ended.wait_until(lock, std::min(until, std::chrono::steady_clock::now() + time),
                              is_over);
    };
    while (true) {
        const std::size_t left = count();
        lock.unlock();
        report(left);
        if (left == 0) {
            return true;
        }
        if (stop || std::chrono::steady_clock::now() >= until) {
            return false;
        }
        lock.lock();
        // Many may be done within a moment. The window does not have to draw each of them.
        wait(10ms, [&] { return count() == 0; });
        wait(40ms, [&] { return count() != left; });
    }
}

void BuildQueue::QueueTask(std::function<void()> task) {
    std::scoped_lock lock{mutex};
    AddTask(std::move(task));
}

void BuildQueue::WaitTasks() {
    std::unique_lock lock{mutex};
    work_ended.wait(lock, [this] { return tasks_left == 0; });
}

void BuildQueue::WhenGroupEnds(const void* group, std::function<void(bool are_done)> task) {
    std::scoped_lock lock{mutex};
    const auto found = groups.find(group);
    if (found == groups.end()) {
        AddTask([task = std::move(task)] { task(true); });
    } else {
        found->second.at_end.push_back(std::move(task));
    }
}

void BuildQueue::Work() {
    Common::SetCurrentThreadName(name.c_str());
    std::unique_lock lock{mutex};
    while (true) {
        BuildJob* job = TakeJob(BuildPriority::Now);
        if (!job) {
            job = TakeJob(BuildPriority::Soon);
        }
        if (!job && !tasks.empty()) {
            auto task = std::move(tasks.front());
            tasks.pop_front();
            lock.unlock();
            task();
            task = {};
            lock.lock();
            --tasks_left;
            work_ended.notify_all();
            continue;
        }
        if (!job) {
            job = TakeJob(BuildPriority::Later);
        }
        if (job) {
            RunJob(lock, *job);
        } else if (is_closing) {
            return;
        } else {
            work_there.wait(lock);
        }
    }
}

BuildJob* BuildQueue::TakeJob(BuildPriority priority) {
    auto& line = waiting[static_cast<std::size_t>(priority)];
    if (line.empty()) {
        return nullptr;
    }
    BuildJob* const job = line.front();
    line.pop_front();
    return job;
}

void BuildQueue::RunJob(std::unique_lock<std::mutex>& lock, BuildJob& job) {
    const void* const group = job.group;
    job.state.store(BuildJob::State::Running, std::memory_order_relaxed);
    lock.unlock();
    job.Run();
    lock.lock();
    // Its owner may destroy it as soon as it is done, so it is not touched after this.
    job.state.store(BuildJob::State::Done, std::memory_order_release);
    LeaveGroup(group);
    work_ended.notify_all();
}

void BuildQueue::LeaveGroup(const void* group) {
    const auto found = groups.find(group);
    if (--found->second.left != 0) {
        return;
    }
    const bool are_done = !found->second.was_canceled;
    for (auto& task : found->second.at_end) {
        AddTask([task = std::move(task), are_done] { task(are_done); });
    }
    groups.erase(found);
}

void BuildQueue::AddTask(std::function<void()> task) {
    tasks.push_back(std::move(task));
    ++tasks_left;
    work_there.notify_one();
}

} // namespace Common
