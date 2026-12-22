// Compute-bound benchmark: dense double matrix multiplication (i-k-j order).
// Sequential baseline (workers=0) versus parallel row partitioning.

#include "bench_common.hpp"

#include "caldera/parallel.hpp"
#include "caldera/runtime.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace {

void matmul_rows(const std::vector<double>& a, const std::vector<double>& b, std::vector<double>& c,
                 std::size_t n, std::size_t begin, std::size_t end) {
  for (std::size_t i = begin; i < end; ++i) {
    double* ci = c.data() + i * n;
    const double* ai = a.data() + i * n;
    for (std::size_t k = 0; k < n; ++k) {
      const double aik = ai[k];
      const double* bk = b.data() + k * n;
      for (std::size_t j = 0; j < n; ++j) {
        ci[j] += aik * bk[j];
      }
    }
  }
}

void fill(std::vector<double>& matrix, unsigned seed) {
  for (std::size_t i = 0; i < matrix.size(); ++i) {
    matrix[i] = static_cast<double>((i * 131 + seed) % 1000) / 1000.0;
  }
}

double checksum(const std::vector<double>& matrix) {
  double sum = 0.0;
  for (const double value : matrix) {
    sum += value;
  }
  return sum;
}

}  // namespace

int main(int argc, char** argv) {
  const auto args = caldera::bench::parse_args(argc, argv);
  const std::size_t n = args.size != 0 ? static_cast<std::size_t>(args.size) : 384;

  std::vector<double> a(n * n);
  std::vector<double> b(n * n);
  std::vector<double> c(n * n);
  fill(a, 1);
  fill(b, 2);

  caldera::bench::Recorder recorder("matmul", args.out);
  const std::string param = "n=" + std::to_string(n);
  const double flops =
      2.0 * static_cast<double>(n) * static_cast<double>(n) * static_cast<double>(n);

  const double sequential = caldera::bench::median_ms(
      [&] {
        std::fill(c.begin(), c.end(), 0.0);
        matmul_rows(a, b, c, n, 0, n);
      },
      args.warmup, args.reps);
  recorder.emit(0, param, "time_ms", sequential, "ms");
  recorder.emit(0, param, "gflops", flops / (sequential * 1e6), "GFLOP/s");

  for (const auto workers : args.workers) {
    caldera::Runtime runtime(caldera::Config{.worker_count = workers,
                                             .scheduler = caldera::SchedulerKind::centralized,
                                             .pin_workers = args.pin,
                                             .profiling = true});
    const double parallel = caldera::bench::median_ms(
        [&] {
          std::fill(c.begin(), c.end(), 0.0);
          caldera::parallel_for(runtime, n,
                                [&](std::size_t i) { matmul_rows(a, b, c, n, i, i + 1); });
        },
        args.warmup, args.reps);
    recorder.emit(workers, param, "time_ms", parallel, "ms");
    recorder.emit(workers, param, "gflops", flops / (parallel * 1e6), "GFLOP/s");
    runtime.shutdown();
  }

  std::fprintf(stderr, "matmul %s checksum=%.6f\n", param.c_str(), checksum(c));
  return 0;
}
