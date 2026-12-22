#pragma once

#include "caldera/common.hpp"

#include <atomic>
#include <condition_variable>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

namespace caldera {

// Advisory cancellation flag shared between a task and its handle.
// Memory order is relaxed by design: cancellation is racy with acquisition and
// is never used to publish data (see docs/runtime-design.md §5).
class TaskControl {
public:
  void cancel() noexcept { cancelled_.store(true, std::memory_order_relaxed); }
  bool cancelled() const noexcept { return cancelled_.load(std::memory_order_relaxed); }

private:
  std::atomic<bool> cancelled_{false};
};

// Completion flag with optional captured exception.
class CompletionState {
public:
  void complete(std::exception_ptr error = nullptr) noexcept {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      done_ = true;
      error_ = std::move(error);
    }
    cv_.notify_all();
  }

  void wait() {
    std::unique_lock<std::mutex> lock(mutex_);
    cv_.wait(lock, [this] { return done_; });
    if (error_) {
      std::rethrow_exception(error_);
    }
  }

  bool ready() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return done_;
  }

private:
  mutable std::mutex mutex_;
  std::condition_variable cv_;
  bool done_ = false;
  std::exception_ptr error_;
};

// Countdown group. Tasks attached to the group release exactly one count each
// (normal completion, cancellation, or body exception: invariant I3).
class TaskGroup {
public:
  explicit TaskGroup(std::size_t count = 0) : remaining_(count) {}

  void add(std::size_t n = 1) noexcept { remaining_.fetch_add(n, std::memory_order_relaxed); }

  void done() noexcept {
    if (remaining_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
      std::lock_guard<std::mutex> lock(mutex_);
      cv_.notify_all();
    }
  }

  void wait() {
    std::unique_lock<std::mutex> lock(mutex_);
    cv_.wait(lock, [this] { return remaining_.load(std::memory_order_acquire) == 0; });
  }

  bool ready() const noexcept { return remaining_.load(std::memory_order_acquire) == 0; }
  std::size_t remaining() const noexcept {
    return remaining_.load(std::memory_order_relaxed);
  }

private:
  mutable std::mutex mutex_;
  std::condition_variable cv_;
  std::atomic<std::size_t> remaining_;
};

// A unit of work owned by the scheduler until a worker acquires it.
class Task {
public:
  using Fn = std::function<void()>;

  Task(TaskId id, Fn fn, TaskPriority priority, std::shared_ptr<TaskGroup> group,
       std::shared_ptr<TaskControl> control, std::shared_ptr<CompletionState> completion,
       std::uint32_t name_id, Clock::time_point enqueue_time)
      : id_(id),
        fn_(std::move(fn)),
        priority_(priority),
        group_(std::move(group)),
        control_(std::move(control)),
        completion_(std::move(completion)),
        name_id_(name_id),
        enqueue_time_(enqueue_time) {}

  Task(const Task&) = delete;
  Task& operator=(const Task&) = delete;
  Task(Task&&) = delete;
  Task& operator=(Task&&) = delete;

  TaskId id() const noexcept { return id_; }
  TaskPriority priority() const noexcept { return priority_; }
  std::uint32_t name_id() const noexcept { return name_id_; }
  Clock::time_point enqueue_time() const noexcept { return enqueue_time_; }
  bool executed() const noexcept { return executed_.load(std::memory_order_acquire); }

  // Executes the body at most once, then releases completion and group state.
  // Never propagates exceptions to the worker.
  void run();

private:
  TaskId id_;
  Fn fn_;
  TaskPriority priority_;
  std::shared_ptr<TaskGroup> group_;
  std::shared_ptr<TaskControl> control_;
  std::shared_ptr<CompletionState> completion_;
  std::uint32_t name_id_;
  Clock::time_point enqueue_time_;
  std::atomic<bool> executed_{false};
};

using TaskPtr = std::unique_ptr<Task>;

// Void completion handle returned by Runtime::submit.
class TaskHandle {
public:
  TaskHandle() = default;
  TaskHandle(std::shared_ptr<CompletionState> completion, std::shared_ptr<TaskControl> control)
      : completion_(std::move(completion)), control_(std::move(control)) {}

  void wait() const {
    if (completion_) completion_->wait();
  }
  bool ready() const noexcept { return !completion_ || completion_->ready(); }
  void cancel() const noexcept {
    if (control_) control_->cancel();
  }
  bool valid() const noexcept { return static_cast<bool>(completion_); }

private:
  std::shared_ptr<CompletionState> completion_;
  std::shared_ptr<TaskControl> control_;
};

// Single-consumer value future. TaskHandle is the void equivalent.
template <typename T>
class Future {
public:
  static_assert(!std::is_void_v<T>, "use TaskHandle for void completion");

  struct SharedState {
    std::mutex mutex;
    std::condition_variable cv;
    std::optional<T> value;
    std::exception_ptr error;
    bool done = false;
  };

  Future() = default;
  explicit Future(std::shared_ptr<SharedState> state) : state_(std::move(state)) {}

  // May be called once per future: the value is moved out.
  T get() {
    wait();
    std::lock_guard<std::mutex> lock(state_->mutex);
    if (state_->error) {
      std::rethrow_exception(state_->error);
    }
    return std::move(*state_->value);
  }

  void wait() const {
    std::unique_lock<std::mutex> lock(state_->mutex);
    state_->cv.wait(lock, [this] { return state_->done; });
  }

  bool ready() const {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->done;
  }

  bool valid() const noexcept { return static_cast<bool>(state_); }

private:
  std::shared_ptr<SharedState> state_;
};

template <typename T>
class Promise {
public:
  Promise() : state_(std::make_shared<typename Future<T>::SharedState>()) {}

  Future<T> get_future() const { return Future<T>(state_); }

  void set_value(T value) {
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      state_->value.emplace(std::move(value));
      state_->done = true;
    }
    state_->cv.notify_all();
  }

  void set_exception(std::exception_ptr error) {
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      state_->error = std::move(error);
      state_->done = true;
    }
    state_->cv.notify_all();
  }

private:
  std::shared_ptr<typename Future<T>::SharedState> state_;
};

}  // namespace caldera
