#include "caldera/parallel.hpp"
#include "caldera/runtime.hpp"
#include "test_framework.hpp"

#include <atomic>
#include <cstdint>
#include <memory>

using namespace caldera;

CALDERA_TEST(million_noop_tasks_execute) {
  Runtime runtime(Config{.worker_count = 8, .profiling = false});
  constexpr int count = 1'000'000;
  auto group = std::make_shared<TaskGroup>();
  for (int i = 0; i < count; ++i) {
    runtime.submit([] {}, TaskOptions{.priority = TaskPriority::normal, .name = "", .group = group});
  }
  group->wait();

  const auto stats = runtime.scheduler_stats();
  CHECK_EQ(stats.submitted, std::uint64_t{count});
  CHECK_EQ(stats.acquired, std::uint64_t{count});
  CHECK_EQ(stats.queue_length, std::uint64_t{0});
}

CALDERA_TEST(repeated_create_destroy_releases_resources) {
  for (int i = 0; i < 50; ++i) {
    Runtime runtime(Config{.worker_count = 4, .profiling = false});
    auto handle = runtime.submit([] {});
    handle.wait();
  }
}

CALDERA_TEST(large_parallel_for_with_varied_grains) {
  Runtime runtime(Config{.worker_count = 8, .profiling = false});
  constexpr std::size_t n = 2'000'000;
  std::atomic<std::uint64_t> sum{0};
  for (const std::size_t grain : {std::size_t{1}, std::size_t{128}, std::size_t{8192}}) {
    sum.store(0);
    parallel_for(
        runtime, n,
        [&sum](std::size_t i) { sum.fetch_add(i & 1, std::memory_order_relaxed); },
        ParallelOptions{.grain = grain});
    CHECK_EQ(sum.load(), std::uint64_t{n / 2});
  }
}
