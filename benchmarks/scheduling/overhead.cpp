// Scheduling benchmark: no-op task throughput through the runtime,
// profiling on/off overhead, and a parallel_for grain sweep.

#include "bench_common.hpp"

#include "caldera/parallel.hpp"
#include "caldera/runtime.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

int main(int argc, char** argv) {
  const auto args = caldera::bench::parse_args(argc, argv);
  caldera::bench::Recorder recorder("scheduling", args.out);

  const std::uint64_t task_count = args.size != 0 ? args.size : 200'000;

  // ---- No-op task throughput, profiling on/off ---------------------------
  for (const bool profiling : {false, true}) {
    const std::string param = profiling ? "profiling=on" : "profiling=off";
    for (const auto workers : args.workers) {
      caldera::Runtime runtime(
          caldera::Config{.worker_count = workers, .profiling = profiling});
      auto group = std::make_shared<caldera::TaskGroup>();
      const double ms = caldera::bench::median_ms(
          [&] {
            for (std::uint64_t i = 0; i < task_count; ++i) {
              runtime.submit([] {}, caldera::TaskOptions{.priority = caldera::TaskPriority::normal,
                                                         .name = "",
                                                         .group = group});
            }
            group->wait();
          },
          args.warmup, args.reps);

      recorder.emit(workers, param, "time_ms", ms, "ms");
      recorder.emit(workers, param, "ns_per_task",
                    ms * 1e6 / static_cast<double>(task_count), "ns");
      recorder.emit(workers, param, "tasks_per_sec",
                    static_cast<double>(task_count) / (ms / 1000.0), "tasks/s");

      const auto stats = runtime.scheduler_stats();
      recorder.emit(workers, param, "max_queue_length",
                    static_cast<double>(stats.max_queue_length), "tasks");
      recorder.emit(workers, param, "worker_waits",
                    static_cast<double>(stats.worker_waits), "episodes");
      runtime.shutdown();
    }
  }

  // ---- parallel_for grain sweep -----------------------------------------
  const std::size_t n = 262144;
  std::vector<std::uint64_t> values(n);
  for (const auto workers : args.workers) {
    caldera::Runtime runtime(caldera::Config{.worker_count = workers, .profiling = false});
    for (const std::size_t grain :
         {std::size_t{1}, std::size_t{16}, std::size_t{64}, std::size_t{256},
          std::size_t{1024}, std::size_t{4096}, std::size_t{16384}}) {
      const std::string param = "grain=" + std::to_string(grain);
      const double ms = caldera::bench::median_ms(
          [&] {
            caldera::parallel_for(
                runtime, n,
                [&values](std::size_t i) { values[i] = static_cast<std::uint64_t>(i) * 2654435761U; },
                caldera::ParallelOptions{.grain = grain});
          },
          args.warmup, args.reps);
      recorder.emit(workers, param, "time_ms", ms, "ms");
      recorder.emit(workers, param, "ns_per_element", ms * 1e6 / static_cast<double>(n), "ns");
    }
    runtime.shutdown();
  }

  return 0;
}
