#include "caldera/memory.hpp"
#include "test_framework.hpp"

#include <cstdint>
#include <new>
#include <vector>

using namespace caldera;

CALDERA_TEST(system_allocator_alignment_and_stats) {
  SystemAllocator allocator;
  void* ptr = allocator.allocate(1000, 64);
  CHECK(ptr != nullptr);
  CHECK_EQ(reinterpret_cast<std::uintptr_t>(ptr) % 64, std::uintptr_t{0});

  auto stats = allocator.stats();
  CHECK_EQ(stats.allocations, std::uint64_t{1});
  CHECK_EQ(stats.bytes_in_use, std::uint64_t{1000});

  allocator.deallocate(ptr, 1000);
  CHECK_EQ(allocator.stats().bytes_in_use, std::uint64_t{0});
}

CALDERA_TEST(pool_allocator_aligns_reuses_and_counts) {
  PoolAllocator pool(64, 64, 8);
  std::vector<void*> blocks;
  for (int i = 0; i < 32; ++i) {
    blocks.push_back(pool.allocate(64));
    CHECK_EQ(reinterpret_cast<std::uintptr_t>(blocks.back()) % 64, std::uintptr_t{0});
  }
  CHECK_EQ(pool.stats().allocations, std::uint64_t{32});
  CHECK_EQ(pool.stats().bytes_in_use, std::uint64_t{32 * 64});
  CHECK_EQ(pool.stats().bytes_reserved, std::uint64_t{4 * 8 * 64});

  void* last = blocks.back();
  for (void* block : blocks) {
    pool.deallocate(block);
  }
  CHECK_EQ(pool.stats().bytes_in_use, std::uint64_t{0});
  // LIFO free list: the most recently freed block is reused first.
  CHECK_EQ(pool.allocate(64), last);

  bool threw = false;
  try {
    (void)pool.allocate(65);
  } catch (const std::bad_alloc&) {
    threw = true;
  }
  CHECK(threw);
}

CALDERA_TEST(arena_allocator_reset_reuses_memory) {
  ArenaAllocator arena(4096);
  void* first = arena.allocate(128);
  void* second = arena.allocate(64, 64);
  CHECK_EQ(reinterpret_cast<std::uintptr_t>(second) % 64, std::uintptr_t{0});
  CHECK(arena.stats().bytes_in_use >= 192);
  const auto reserved = arena.stats().bytes_reserved;
  CHECK(reserved >= 4096);

  arena.reset();
  CHECK_EQ(arena.stats().bytes_in_use, std::uint64_t{0});
  CHECK_EQ(arena.allocate(128), first);
}

CALDERA_TEST(arena_allocator_handles_large_requests) {
  ArenaAllocator arena(1024);
  void* large = arena.allocate(64 * 1024, 64);
  CHECK(large != nullptr);
  CHECK_EQ(reinterpret_cast<std::uintptr_t>(large) % 64, std::uintptr_t{0});
  CHECK(arena.stats().bytes_reserved >= 64 * 1024);
}

CALDERA_TEST(per_worker_pools_are_independent) {
  PerWorkerPools pools(4, 32, 32, 16);
  CHECK_EQ(pools.size(), std::size_t{4});

  void* block = pools.get(0).allocate(32);
  CHECK_EQ(pools.get(0).stats().bytes_in_use, std::uint64_t{32});
  CHECK_EQ(pools.get(1).stats().bytes_in_use, std::uint64_t{0});

  pools.get(0).deallocate(block);
  CHECK_EQ(pools.get(0).stats().bytes_in_use, std::uint64_t{0});

  bool threw = false;
  try {
    (void)pools.get(99);
  } catch (const CalderaError&) {
    threw = true;
  }
  CHECK(threw);
}
