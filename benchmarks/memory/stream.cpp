// Memory-bound benchmark: triad a = b + 1.5*c over large arrays.
// Reports effective GB/s (3 streams) for the sequential baseline and
// parallel execution.

#include "bench_common.hpp"

#include "caldera/parallel.hpp"
#include "caldera/runtime.hpp"

#include <cstdio>
#include <string>
#include <vector>

int main(int argc, char** argv) {
  const auto args = caldera::bench::parse_args(argc, argv);
  const std::size_t n = args.size != 0 ? static_cast<std::size_t>(args.size) : 16'000'000;

  std::vector<double> a(n, 0.0);
  std::vector<double> b(n);
  std::vector<double> c(n);
  for (std::size_t i = 0; i < n; ++i) {
    b[i] = 1.0 + static_cast<double>(i % 97) * 0.01;
    c[i] = 0.5 + static_cast<double>(i % 89) * 0.02;
  }

  caldera::bench::Recorder recorder("stream", args.out);
  const std::string param = "n=" + std::to_string(n);
  const double bytes = 3.0 * static_cast<double>(n) * static_cast<double>(sizeof(double));

  auto run_range = [&](std::size_t begin, std::size_t end) {
    for (std::size_t i = begin; i < end; ++i) {
      a[i] = b[i] + 1.5 * c[i];
    }
  };

  const double sequential =
      caldera::bench::median_ms([&] { run_range(0, n); }, args.warmup, args.reps);
  recorder.emit(0, param, "time_ms", sequential, "ms");
  recorder.emit(0, param, "bandwidth_gbps", bytes / (sequential * 1e6), "GB/s");

  for (const auto workers : args.workers) {
    caldera::Runtime runtime(caldera::Config{.worker_count = workers,
                                             .pin_workers = args.pin,
                                             .profiling = false});
    const double parallel = caldera::bench::median_ms(
        [&] {
          caldera::parallel_for(
              runtime, n, [&](std::size_t i) { a[i] = b[i] + 1.5 * c[i]; },
              caldera::ParallelOptions{.grain = 16384});
        },
        args.warmup, args.reps);
    recorder.emit(workers, param, "time_ms", parallel, "ms");
    recorder.emit(workers, param, "bandwidth_gbps", bytes / (parallel * 1e6), "GB/s");
    runtime.shutdown();
  }

  double sum = 0.0;
  for (const double value : a) {
    sum += value;
  }
  std::fprintf(stderr, "stream %s checksum=%.6f\n", param.c_str(), sum);
  return 0;
}
