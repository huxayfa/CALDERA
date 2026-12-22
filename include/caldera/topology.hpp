#pragma once

#include "caldera/common.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace caldera {

enum class CacheType { data, instruction, unified, unknown };

struct CacheLevel {
  int level = 0;
  CacheType type = CacheType::unknown;
  std::size_t size_bytes = 0;
  std::vector<int> shared_cpus;
};

struct CoreInfo {
  int package_id = 0;
  int core_id = 0;
  std::vector<int> logical_cpus;  // SMT siblings
};

struct NumaNodeInfo {
  int id = 0;
  std::vector<int> cpus;
  std::uint64_t memory_bytes = 0;
};

// Hardware topology model: discovered from sysfs on Linux, or simulated.
class Topology {
public:
  // Never throws: falls back to a simulated topology if discovery fails.
  static Topology discover();
  // Presets: "single-core", "generic-4c8t-single-numa", "dual-socket-numa".
  static Topology simulated(std::string_view preset);

  const std::string& source() const noexcept { return source_; }
  const std::vector<int>& online_cpus() const noexcept { return online_cpus_; }
  const std::vector<CoreInfo>& cores() const noexcept { return cores_; }
  const std::vector<NumaNodeInfo>& numa_nodes() const noexcept { return numa_nodes_; }
  const std::vector<CacheLevel>& caches() const noexcept { return caches_; }

  std::size_t logical_cpu_count() const noexcept { return online_cpus_.size(); }
  std::size_t physical_core_count() const noexcept { return cores_.size(); }
  std::size_t package_count() const noexcept;

  // One logical CPU per physical core, for worker placement that avoids SMT
  // siblings until workers exceed physical cores.
  std::vector<int> distinct_physical_cpus() const;

  std::string describe() const;

private:
  std::string source_;
  std::vector<int> online_cpus_;
  std::vector<CoreInfo> cores_;
  std::vector<NumaNodeInfo> numa_nodes_;
  std::vector<CacheLevel> caches_;
};

// "0-3,6,8-9" -> {0,1,2,3,6,8,9}
std::vector<int> parse_cpu_list(std::string_view text);
std::string format_cpu_list(const std::vector<int>& cpus);

// Best-effort affinity of the calling thread. Returns false if unsupported.
bool pin_current_thread_to_cpu(int cpu);

}  // namespace caldera
