#include "caldera/parallel.hpp"
#include "caldera/runtime.hpp"
#include "test_framework.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

using namespace caldera;

CALDERA_TEST(every_task_executes_exactly_once) {
  Runtime runtime(Config{.worker_count = 4, .profiling = true});
  constexpr int producers = 4;
  constexpr int tasks_per_producer = 2000;
  constexpr int total = producers * tasks_per_producer;

  std::vector<std::atomic<int>> counters(total);
  for (auto& counter : counters) {
    counter.store(0);
  }

  auto group = std::make_shared<TaskGroup>();
  std::vector<std::thread> threads;
  threads.reserve(producers);
  for (int producer = 0; producer < producers; ++producer) {
    threads.emplace_back([&, producer] {
      for (int i = 0; i < tasks_per_producer; ++i) {
        const int index = producer * tasks_per_producer + i;
        runtime.submit(
            [&counters, index] { counters[index].fetch_add(1, std::memory_order_relaxed); },
            TaskOptions{.priority = TaskPriority::normal, .name = "", .group = group});
      }
    });
  }
  for (auto& thread : threads) {
    thread.join();
  }
  group->wait();

  for (int i = 0; i < total; ++i) {
    REQUIRE_EQ(counters[i].load(), 1);
  }
}

CALDERA_TEST(cancelled_queued_task_never_runs) {
  Runtime runtime(Config{.worker_count = 1});
  std::atomic<bool> release{false};
  std::atomic<int> blocker_done{0};

  auto blocker = runtime.submit([&] {
    while (!release.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    blocker_done.fetch_add(1);
  });

  std::atomic<int> victim_runs{0};
  auto victim = runtime.submit([&] { victim_runs.fetch_add(1); });
  victim.cancel();

  release.store(true, std::memory_order_release);
  blocker.wait();
  victim.wait();
  runtime.wait_idle();

  CHECK_EQ(victim_runs.load(), 0);
  CHECK_EQ(blocker_done.load(), 1);
}

CALDERA_TEST(shutdown_drains_accepted_work) {
  std::atomic<int> executed{0};
  {
    Runtime runtime(Config{.worker_count = 3});
    for (int i = 0; i < 1000; ++i) {
      runtime.submit([&executed] { executed.fetch_add(1, std::memory_order_relaxed); });
    }
  }  // destructor: shutdown drains accepted work
  CHECK_EQ(executed.load(), 1000);
}

CALDERA_TEST(submit_after_shutdown_throws) {
  Runtime runtime(Config{.worker_count = 1});
  runtime.shutdown();
  bool threw = false;
  try {
    runtime.submit([] {});
  } catch (const CalderaError&) {
    threw = true;
  }
  CHECK(threw);
}

// Randomized property test: parallel writes always match the sequential
// result, for random sizes and grain sizes.
CALDERA_TEST(randomized_parallel_for_matches_sequential) {
  Runtime runtime(Config{.worker_count = 4});
  std::uint64_t seed = 12345;
  auto next = [&seed] {
    seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
    return seed;
  };

  for (int trial = 0; trial < 25; ++trial) {
    const std::size_t n = static_cast<std::size_t>(next() % 5000);
    const std::size_t grain = 1 + static_cast<std::size_t>(next() % 64);
    std::vector<std::uint64_t> values(n, 0);

    parallel_for(
        runtime, n,
        [&values](std::size_t i) { values[i] = static_cast<std::uint64_t>(i) * i + 7; },
        ParallelOptions{.grain = grain});

    for (std::size_t i = 0; i < n; ++i) {
      REQUIRE_EQ(values[i], static_cast<std::uint64_t>(i) * i + 7);
    }
  }
}
