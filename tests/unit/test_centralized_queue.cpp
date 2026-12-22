#include "caldera/scheduler.hpp"
#include "test_framework.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

using namespace caldera;

namespace {

TaskPtr make_queued_task(TaskId id, TaskPriority priority) {
  return std::make_unique<Task>(id, [] {}, priority, nullptr, nullptr, nullptr, 0, Clock::now());
}

std::vector<TaskId> drain(Scheduler& scheduler) {
  std::vector<TaskId> ids;
  while (auto task = scheduler.acquire(0)) {
    ids.push_back(task->id());
  }
  return ids;
}

}  // namespace

CALDERA_TEST(centralized_priority_fifo_order) {
  auto scheduler = make_centralized_scheduler();
  scheduler->submit(make_queued_task(1, TaskPriority::low));
  scheduler->submit(make_queued_task(2, TaskPriority::normal));
  scheduler->submit(make_queued_task(3, TaskPriority::high));
  scheduler->submit(make_queued_task(4, TaskPriority::normal));
  scheduler->request_stop();

  CHECK(drain(*scheduler) == (std::vector<TaskId>{3, 2, 4, 1}));
}

CALDERA_TEST(centralized_stats_track_queue) {
  auto scheduler = make_centralized_scheduler();
  for (TaskId id = 1; id <= 5; ++id) {
    scheduler->submit(make_queued_task(id, TaskPriority::normal));
  }

  auto stats = scheduler->stats();
  CHECK_EQ(stats.submitted, std::uint64_t{5});
  CHECK_EQ(stats.queue_length, std::uint64_t{5});
  CHECK_EQ(stats.max_queue_length, std::uint64_t{5});

  auto task = scheduler->acquire(0);
  CHECK(task != nullptr);
  stats = scheduler->stats();
  CHECK_EQ(stats.acquired, std::uint64_t{1});
  CHECK_EQ(stats.queue_length, std::uint64_t{4});

  scheduler->request_stop();
  while (scheduler->acquire(0)) {
  }
}

CALDERA_TEST(centralized_blocking_acquire_wakes_on_submit) {
  auto scheduler = make_centralized_scheduler();
  std::atomic<bool> received{false};

  std::thread consumer([&] {
    auto task = scheduler->acquire(0);
    if (task) {
      received.store(true);
    }
  });

  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  CHECK(!received.load());
  scheduler->submit(make_queued_task(7, TaskPriority::normal));
  consumer.join();
  CHECK(received.load());
  CHECK(scheduler->stats().worker_waits >= 1);
  scheduler->request_stop();
}

CALDERA_TEST(centralized_drains_after_stop) {
  auto scheduler = make_centralized_scheduler();
  scheduler->submit(make_queued_task(1, TaskPriority::normal));
  scheduler->submit(make_queued_task(2, TaskPriority::normal));
  scheduler->request_stop();

  CHECK(scheduler->acquire(0) != nullptr);
  CHECK(scheduler->acquire(0) != nullptr);
  CHECK(scheduler->acquire(0) == nullptr);
}
