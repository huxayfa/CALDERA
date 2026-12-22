#include "caldera/profiler.hpp"
#include "test_framework.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using namespace caldera;

CALDERA_TEST(profiler_summary_statistics) {
  Profiler profiler(2, true);
  const auto name = profiler.intern("kernel");
  CHECK(name > 0);
  CHECK_EQ(profiler.intern("kernel"), name);

  const auto base = Clock::now();
  using std::chrono::milliseconds;
  profiler.record(0, 1, name, base, base + milliseconds(2), base + milliseconds(4));
  profiler.record(0, 2, name, base, base + milliseconds(3), base + milliseconds(5));
  profiler.record(1, 3, name, base, base + milliseconds(4), base + milliseconds(8));

  const auto summary = profiler.summary();
  CHECK(summary.enabled);
  CHECK_EQ(summary.tasks, std::uint64_t{3});
  CHECK_EQ(summary.workers.size(), std::size_t{2});
  CHECK_EQ(summary.task_duration.count, std::uint64_t{3});
  CHECK(summary.task_duration.p50_ns > 0);
  CHECK(summary.queue_wait.p50_ns >= 0);
  CHECK(summary.makespan_ns > 0);
  CHECK(summary.average_utilization > 0);
  CHECK(summary.throughput_tasks_per_sec > 0);
  CHECK(!profiler.report().empty());
}

CALDERA_TEST(profiler_trace_export) {
  Profiler profiler(1, true);
  const auto name = profiler.intern("task\"quoted");
  const auto base = Clock::now();
  profiler.record(0, 9, name, base, base + std::chrono::microseconds(10),
                  base + std::chrono::microseconds(20));

  const auto path = std::filesystem::temp_directory_path() / "caldera_trace_test.json";
  profiler.write_trace_json(path.string());

  std::ifstream in(path);
  const std::string content((std::istreambuf_iterator<char>(in)),
                            std::istreambuf_iterator<char>());
  CHECK(!content.empty());
  CHECK_EQ(content.front(), '[');
  CHECK(content.find("task\\\"quoted") != std::string::npos);
  std::filesystem::remove(path);
}

CALDERA_TEST(profiler_summary_export) {
  Profiler profiler(2, true);
  const auto name = profiler.intern("kernel");
  const auto base = Clock::now();
  profiler.record(0, 1, name, base, base + std::chrono::microseconds(5),
                  base + std::chrono::microseconds(15));

  const auto path = std::filesystem::temp_directory_path() / "caldera_summary_test.json";
  profiler.write_summary_json(path.string());

  std::ifstream in(path);
  const std::string content((std::istreambuf_iterator<char>(in)),
                            std::istreambuf_iterator<char>());
  CHECK(content.find("\"tasks\": 1") != std::string::npos);
  CHECK(content.find("\"workers\"") != std::string::npos);
  std::filesystem::remove(path);
}

CALDERA_TEST(profiler_disabled_records_nothing) {
  Profiler profiler(2, false);
  const auto base = Clock::now();
  profiler.record(0, 1, 0, base, base, base + std::chrono::nanoseconds(5));
  CHECK_EQ(profiler.record_count(), std::size_t{0});
  CHECK_EQ(profiler.summary().tasks, std::uint64_t{0});
}
