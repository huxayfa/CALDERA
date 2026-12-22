# Memory Subsystem Design

## 1. Allocator interface

```cpp
class Allocator {
public:
  virtual ~Allocator() = default;
  virtual void* allocate(std::size_t bytes, std::size_t alignment = kDefaultAlignment) = 0;
  virtual void deallocate(void* ptr, std::size_t bytes = 0) noexcept = 0;
  virtual const char* name() const noexcept = 0;
  virtual AllocatorStats stats() const noexcept;
};
```

Rules:

- `allocate` returns memory aligned to at least `alignment` (power of two) or throws
  `std::bad_alloc`.
- The pointer returned by `allocate` must be released by the same allocator instance.
- `deallocate(nullptr)` is a no-op.
- The `bytes` argument to `deallocate` is a hint used by arena-style allocators; pools ignore it.
- Thread safety is per allocator and documented: `SystemAllocator` is thread-safe;
  `PoolAllocator` and `ArenaAllocator` are **not**; `PerWorkerPools` gives each worker its own
  instance.

## 2. Implementations

| Allocator | Design | Intended use |
|---|---|---|
| `SystemAllocator` | POSIX `posix_memalign` + `free`; atomic stats | default, general purpose |
| `PoolAllocator` | fixed-size blocks, intrusive free list, chunk growth | per-task objects, fixed-size records |
| `ArenaAllocator` | bump allocation over chunks; `reset()` reuses chunks | per-task scratch memory with bulk release |
| `PerWorkerPools` | one `PoolAllocator` per worker index | contention-free hot-path allocation |

`PoolAllocator` rounds the block size up so every block is aligned; chunks are allocated aligned to
the requested alignment. The free list stores the next pointer inside free blocks (blocks are at
least pointer-sized). Misuse (double free, foreign pointer) is undefined behavior by contract; the
pool is an internal performance tool, not a hardened general allocator.

## 3. Statistics

`AllocatorStats` exposes allocation count, deallocation count, bytes in use, peak bytes in use and
bytes reserved. System-allocator stats use relaxed atomics (accounting only, not synchronization).
Pool/arena stats are plain fields and are only read by their owning thread.

## 4. Adoption policy

The runtime does **not** replace the system allocator by default. The benchmark suite measures
allocation latency and multi-threaded contention for system, pool and arena allocation first.
A pool is adopted in the runtime only if the measurement shows a meaningful effect on a named
metric, and the decision is recorded in an ADR with the numbers. `docs/decisions/0004-allocator-strategy.md`
records the current policy.

## 5. NUMA placement

`SystemAllocator` does not currently bind memory to a NUMA node. On this development host there
is a single NUMA node, so there is nothing to measure. The planned `numa_alloc_onnode` backend
(Linux) will sit behind the same interface and be validated on the simulated topology only as a
logic test; real NUMA claims will require a multi-node host.

## 6. Fragmentation and cache locality

- Pools bound fragmentation by construction (fixed block size); the cost is internal
  fragmentation proportional to the block-size rounding.
- Arena allocation is intended for short-lived, bulk-released scratch memory; locality comes from
  sequential placement.
- Cache-line awareness: block sizes should be multiples of the cache line for hot per-worker
  structures; this is a benchmark question, not an assumption.
