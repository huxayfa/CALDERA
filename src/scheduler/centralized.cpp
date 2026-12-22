#include "caldera/scheduler.hpp"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <memory>
#include <mutex>
#include <utility>

namespace caldera {
namespace {

// Single mutex, one condition variable, one FIFO deque per priority level.
// All queue state is guarded by mutex_; counters are relaxed atomics because
// they are statistics, not synchronization.
class CentralizedScheduler final : public Scheduler {
public:
  const char* name() const noexcept override { return "centralized"; }

  void submit(TaskPtr task) override {
    if (!task) {
      throw CalderaError("scheduler.submit: null task");
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      queues_[priority_index(task->priority())].push_back(std::move(task));
      const auto length = ++queue_length_;
      auto peak = max_queue_length_.load(std::memory_order_relaxed);
      while (length > peak && !max_queue_length_.compare_exchange_weak(
                                  peak, length, std::memory_order_relaxed)) {
      }
    }
    submitted_.fetch_add(1, std::memory_order_relaxed);
    cv_.notify_one();
  }

  TaskPtr acquire(WorkerId) override {
    std::unique_lock<std::mutex> lock(mutex_);
    while (!has_work_locked() && !stopping_) {
      worker_waits_.fetch_add(1, std::memory_order_relaxed);
      cv_.wait(lock);
    }
    if (!has_work_locked()) {
      return nullptr;  // stopping and drained (invariant I7)
    }

    TaskPtr task;
    for (std::size_t level = kTaskPriorityLevels; level-- > 0;) {
      auto& queue = queues_[level];
      if (!queue.empty()) {
        task = std::move(queue.front());
        queue.pop_front();
        break;
      }
    }
    --queue_length_;
    acquired_.fetch_add(1, std::memory_order_relaxed);
    return task;
  }

  void request_stop() override {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      stopping_ = true;
    }
    cv_.notify_all();
  }

  SchedulerStats stats() const override {
    SchedulerStats result;
    result.submitted = submitted_.load(std::memory_order_relaxed);
    result.acquired = acquired_.load(std::memory_order_relaxed);
    result.max_queue_length = max_queue_length_.load(std::memory_order_relaxed);
    result.worker_waits = worker_waits_.load(std::memory_order_relaxed);
    {
      std::lock_guard<std::mutex> lock(mutex_);
      result.queue_length = queue_length_;
    }
    return result;
  }

private:
  bool has_work_locked() const {
    for (const auto& queue : queues_) {
      if (!queue.empty()) {
        return true;
      }
    }
    return false;
  }

  mutable std::mutex mutex_;
  std::condition_variable cv_;
  std::array<std::deque<TaskPtr>, kTaskPriorityLevels> queues_;
  std::size_t queue_length_ = 0;  // guarded by mutex_
  bool stopping_ = false;        // guarded by mutex_
  std::atomic<std::uint64_t> submitted_{0};
  std::atomic<std::uint64_t> acquired_{0};
  std::atomic<std::uint64_t> max_queue_length_{0};
  std::atomic<std::uint64_t> worker_waits_{0};
};

}  // namespace

std::unique_ptr<Scheduler> make_centralized_scheduler() {
  return std::make_unique<CentralizedScheduler>();
}

}  // namespace caldera
