#include "caldera/parallel.hpp"
#include "caldera/runtime.hpp"
#include "test_framework.hpp"

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

using namespace caldera;

CALDERA_TEST(parallel_for_matches_sequential) {
  Runtime runtime(Config{.worker_count = 4});
  constexpr std::size_t n = 100000;
  std::vector<int> values(n, 0);

  parallel_for(runtime, n, [&values](std::size_t i) {
    values[i] = static_cast<int>(i * 3 + 1);
  });
  runtime.wait_idle();

  bool ok = true;
  for (std::size_t i = 0; i < n; ++i) {
    if (values[i] != static_cast<int>(i * 3 + 1)) {
      ok = false;
      break;
    }
  }
  CHECK(ok);
}

CALDERA_TEST(parallel_for_grain_sizes_match) {
  Runtime runtime(Config{.worker_count = 4});
  for (const std::size_t grain : {std::size_t{1}, std::size_t{7}, std::size_t{64},
                                  std::size_t{4096}}) {
    std::atomic<std::uint64_t> sum{0};
    parallel_for(
        runtime, 10000,
        [&sum](std::size_t i) { sum.fetch_add(i, std::memory_order_relaxed); },
        ParallelOptions{.grain = grain});
    CHECK_EQ(sum.load(), std::uint64_t{10000} * 9999 / 2);
  }
}

CALDERA_TEST(parallel_reduce_is_deterministic_and_correct) {
  Runtime runtime(Config{.worker_count = 4});
  const auto body = [](std::size_t i) { return static_cast<double>(i % 17) * 0.5; };
  const auto reduce = [](double a, double b) { return a + b; };

  double expected = 0.0;
  for (std::size_t i = 0; i < 5000; ++i) {
    expected += body(i);
  }
  const double first = parallel_reduce(runtime, 5000, 0.0, body, reduce);
  const double second = parallel_reduce(runtime, 5000, 0.0, body, reduce);
  CHECK(first == second);  // same chunking => bit-identical
  CHECK(std::abs(first - expected) < 1e-6);
}

CALDERA_TEST(parallel_for_propagates_exception) {
  Runtime runtime(Config{.worker_count = 2});
  bool threw = false;
  try {
    parallel_for(runtime, 1000, [](std::size_t i) {
      if (i == 500) {
        throw std::runtime_error("chunk failure");
      }
    });
  } catch (const std::runtime_error&) {
    threw = true;
  }
  CHECK(threw);
  runtime.wait_idle();  // no leaked tasks
}

CALDERA_TEST(nested_parallel_for_does_not_deadlock) {
  Runtime runtime(Config{.worker_count = 2});
  std::atomic<int> total{0};
  auto handle = runtime.submit([&runtime, &total] {
    parallel_for(runtime, 100, [&total](std::size_t i) {
      total.fetch_add(static_cast<int>(i), std::memory_order_relaxed);
    });
  });
  handle.wait();
  CHECK_EQ(total.load(), 4950);
}

CALDERA_TEST(submit_value_future) {
  Runtime runtime(Config{.worker_count = 2});
  auto future = runtime.submit_value<int>([] { return 42; });
  CHECK_EQ(future.get(), 42);
}

CALDERA_TEST(profiler_records_parallel_execution) {
  Runtime runtime(Config{.worker_count = 4, .profiling = true});
  parallel_for(runtime, 1024, [](std::size_t) {});
  runtime.wait_idle();  // profiler records are complete only after idle

  const auto summary = runtime.profiler().summary();
  CHECK(summary.tasks >= 1);
  CHECK(summary.average_utilization >= 0.0);
  CHECK(summary.average_utilization <= 1.0 + 1e-9);
}

CALDERA_TEST(runtime_trace_export_end_to_end) {
  Runtime runtime(Config{.worker_count = 2, .profiling = true});
  parallel_for(runtime, 64, [](std::size_t) {});
  runtime.wait_idle();

  const auto path = std::filesystem::temp_directory_path() / "caldera_runtime_trace.json";
  runtime.profiler().write_trace_json(path.string());
  CHECK(std::filesystem::file_size(path) > 0);

  std::ifstream in(path);
  const std::string content((std::istreambuf_iterator<char>(in)),
                            std::istreambuf_iterator<char>());
  CHECK(content.find("parallel_for") != std::string::npos);
  std::filesystem::remove(path);
}
