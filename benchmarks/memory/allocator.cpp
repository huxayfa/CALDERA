// Memory subsystem benchmark: allocation latency and multithreaded
// contention for system, pool, arena and per-worker pool allocators.
//
// Two single-threaded patterns are measured separately because they answer
// different questions:
//   bulk  - allocate kOps blocks, then free them all (growth + page faults)
//   churn - allocate/free one block at a time (steady-state reuse)

#include "bench_common.hpp"

#include "caldera/memory.hpp"

#include <cstddef>
#include <string>
#include <thread>
#include <vector>

int main(int argc, char** argv) {
  const auto args = caldera::bench::parse_args(argc, argv);
  caldera::bench::Recorder recorder("allocator", args.out);

  constexpr std::size_t kOps = 100'000;

  // ---- Single-threaded allocate/free latency -----------------------------
  for (const std::size_t block : {std::size_t{64}, std::size_t{256}}) {
    const std::string suffix = ";block=" + std::to_string(block);

    auto measure_bulk = [&](caldera::Allocator& allocator, const std::string& label) {
      std::vector<void*> pointers(kOps);
      const double ms = caldera::bench::median_ms(
          [&] {
            for (auto& pointer : pointers) {
              pointer = allocator.allocate(block, 64);
            }
            for (auto& pointer : pointers) {
              allocator.deallocate(pointer, block);
            }
          },
          args.warmup, args.reps);
      recorder.emit(0, label + suffix + ";pattern=bulk", "alloc_free_ns_per_op",
                    ms * 1e6 / static_cast<double>(kOps), "ns");
    };

    auto measure_churn = [&](caldera::Allocator& allocator, const std::string& label) {
      const double ms = caldera::bench::median_ms(
          [&] {
            for (std::size_t i = 0; i < kOps; ++i) {
              void* pointer = allocator.allocate(block, 64);
              allocator.deallocate(pointer, block);
            }
          },
          args.warmup, args.reps);
      recorder.emit(0, label + suffix + ";pattern=churn", "alloc_free_ns_per_op",
                    ms * 1e6 / static_cast<double>(kOps), "ns");
    };

    {
      caldera::SystemAllocator allocator;
      measure_bulk(allocator, "allocator=system");
      measure_churn(allocator, "allocator=system");
    }
    {
      caldera::PoolAllocator pool(block, 64, 256);
      measure_bulk(pool, "allocator=pool");
      measure_churn(pool, "allocator=pool");
    }
    {
      // Arena has no per-block free: only the bulk+reset pattern is meaningful.
      caldera::ArenaAllocator arena(1 << 20);
      const double ms = caldera::bench::median_ms(
          [&] {
            for (std::size_t i = 0; i < kOps; ++i) {
              (void)arena.allocate(block, 64);
            }
            arena.reset();
          },
          args.warmup, args.reps);
      recorder.emit(0, "allocator=arena" + suffix + ";pattern=bulk_reset", "alloc_ns_per_op",
                    ms * 1e6 / static_cast<double>(kOps), "ns");
    }
  }

  // ---- Multithreaded contention ------------------------------------------
  constexpr int kThreads = 4;
  constexpr int kThreadOps = 250'000;

  const double system_ms = caldera::bench::median_ms(
      [&] {
        std::vector<std::thread> threads;
        threads.reserve(kThreads);
        for (int t = 0; t < kThreads; ++t) {
          threads.emplace_back([] {
            for (int i = 0; i < kThreadOps; ++i) {
              void* pointer = ::operator new(64);
              ::operator delete(pointer);
            }
          });
        }
        for (auto& thread : threads) {
          thread.join();
        }
      },
      args.warmup, args.reps);
  recorder.emit(kThreads, "allocator=system;threads=4;pattern=churn", "ops_per_sec",
                static_cast<double>(kThreads) * kThreadOps / (system_ms / 1000.0), "ops/s");

  caldera::PerWorkerPools pools(kThreads, 64, 64, 256);
  const double pool_ms = caldera::bench::median_ms(
      [&] {
        std::vector<std::thread> threads;
        threads.reserve(kThreads);
        for (int t = 0; t < kThreads; ++t) {
          threads.emplace_back([&pools, t] {
            auto& pool = pools.get(static_cast<caldera::WorkerId>(t));
            for (int i = 0; i < kThreadOps; ++i) {
              void* pointer = pool.allocate(64);
              pool.deallocate(pointer);
            }
          });
        }
        for (auto& thread : threads) {
          thread.join();
        }
      },
      args.warmup, args.reps);
  recorder.emit(kThreads, "allocator=per_worker_pool;threads=4;pattern=churn", "ops_per_sec",
                static_cast<double>(kThreads) * kThreadOps / (pool_ms / 1000.0), "ops/s");

  return 0;
}
