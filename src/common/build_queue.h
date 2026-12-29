// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include "common/common_types.h"

namespace Common {

class BuildQueue;

/// How soon a job is wanted
enum class BuildPriority : u8 {
    Now,   ///< Something waits for it, or will in a moment
    Soon,  ///< Something would use it if it was there
    Later, ///< Nothing has asked for it yet
};

/// Something that takes long to make, such as a graphics pipeline. A BuildQueue makes it once.
/// It must not be destroyed while it waits or is made: BuildQueue::CancelGroup comes first.
class BuildJob {
public:
    /// Jobs with the same group can be canceled together. The group is only compared.
    explicit BuildJob(const void* group_ = nullptr) : group{group_} {}
    virtual ~BuildJob();

    BuildJob(const BuildJob&) = delete;
    BuildJob& operator=(const BuildJob&) = delete;

    /// Whether Run is through. All that it wrote can be read then.
    [[nodiscard]] bool IsDone() const noexcept {
        return state.load(std::memory_order_acquire) == State::Done;
    }

    /// Whether it is not done, and nothing makes it or is about to
    [[nodiscard]] bool IsIdle() const noexcept {
        return state.load(std::memory_order_acquire) == State::Idle;
    }

protected:
    virtual void Run() = 0;

    /// For one that was made without the queue. Only while it is idle.
    void MarkDone() noexcept {
        state.store(State::Done, std::memory_order_release);
    }

private:
    friend class BuildQueue;

    enum class State : u8 { Idle, Waiting, Running, Done };

    const void* const group;
    std::atomic<State> state{State::Idle};
    BuildPriority priority{};
};

/// Makes jobs on threads of its own. Unlike in a ThreadWorker, the ones that are wanted now go
/// first, and the ones that did not begin can be canceled.
class BuildQueue {
public:
    explicit BuildQueue(std::size_t num_workers, std::string name);
    /// Cancels the jobs and does the tasks that are left.
    ~BuildQueue();

    BuildQueue(const BuildQueue&) = delete;
    BuildQueue& operator=(const BuildQueue&) = delete;

    /// Has a worker make the job. One that waits already is moved forward if it is wanted sooner,
    /// but never back.
    void Queue(BuildJob& job, BuildPriority priority);

    /// Returns when the job is done. If no worker has begun with it, the calling thread makes it.
    /// So nobody waits for the jobs in front of it, or for ever for one that was canceled.
    void WaitFor(BuildJob& job);

    /// Takes the jobs of the group out of the queue, and waits for the ones that have begun. The
    /// others are as before Queue and can be queued again.
    void CancelGroup(const void* group);
    /// The same with all jobs. Tasks stay.
    void CancelAll();

    /// Waits until all jobs of the group are done, but not after `until` or when `stop` is set.
    /// Tells how many are left, each time that changes and at least every 50 ms. Returns whether
    /// all are done. Only for a thread that queues none of them meanwhile.
    bool WaitGroup(const void* group, std::chrono::steady_clock::time_point until,
                   const std::atomic_bool& stop,
                   const std::function<void(std::size_t left)>& report);

    /// Tasks are done by the workers too, before the jobs for later. They cannot be canceled.
    void QueueTask(std::function<void()> task);
    void WaitTasks();

    /// Queues a task once no job of the group waits or runs, which may be at once. It is told
    /// whether they are all done. If not, some were canceled.
    void WhenGroupEnds(const void* group, std::function<void(bool are_done)> task);

private:
    struct Group {
        /// How many of its jobs wait or run
        std::size_t left = 0;
        bool was_canceled = false;
        std::vector<std::function<void(bool)>> at_end;
    };

    void Work();
    BuildJob* TakeJob(BuildPriority priority);
    void RunJob(std::unique_lock<std::mutex>& lock, BuildJob& job);
    void LeaveGroup(const void* group);
    void AddTask(std::function<void()> task);
    /// All jobs without a group
    void Cancel(std::optional<const void*> group);

    const std::string name;
    /// Guards all below, and the states of the jobs. Only IsDone and IsIdle go without it.
    std::mutex mutex;
    std::condition_variable work_there;
    std::condition_variable work_ended;
    std::array<std::deque<BuildJob*>, 3> waiting;
    std::deque<std::function<void()>> tasks;
    std::size_t tasks_left = 0;
    /// Only those with jobs that wait or run
    std::unordered_map<const void*, Group> groups;
    bool is_closing = false;
    std::vector<std::thread> workers;
};

} // namespace Common
