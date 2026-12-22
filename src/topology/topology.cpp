#include "caldera/topology.hpp"

#include "caldera/common.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>

#if defined(__linux__)
#include <pthread.h>
#endif

namespace caldera {
namespace {

std::optional<std::string> read_text_file(const std::string& path) {
  std::ifstream input(path);
  if (!input) {
    return std::nullopt;
  }
  std::string line;
  std::getline(input, line);
  while (!line.empty() &&
         (line.back() == '\n' || line.back() == '\r' || line.back() == ' ')) {
    line.pop_back();
  }
  return line;
}

std::optional<std::string> read_all_text(const std::string& path) {
  std::ifstream input(path);
  if (!input) {
    return std::nullopt;
  }
  std::ostringstream buffer;
  buffer << input.rdbuf();
  return buffer.str();
}

std::optional<std::uint64_t> parse_size_with_suffix(const std::string& text) {
  if (text.empty()) {
    return std::nullopt;
  }
  std::uint64_t multiplier = 1;
  std::string number = text;
  const char suffix = static_cast<char>(std::toupper(static_cast<unsigned char>(number.back())));
  if (suffix == 'K' || suffix == 'M' || suffix == 'G') {
    number.pop_back();
    multiplier = suffix == 'K' ? 1024ULL : (suffix == 'M' ? 1024ULL * 1024 : 1024ULL * 1024 * 1024);
  }
  try {
    return static_cast<std::uint64_t>(std::stoull(number)) * multiplier;
  } catch (...) {
    return std::nullopt;
  }
}

CacheType parse_cache_type(const std::string& text) {
  if (text == "Data") {
    return CacheType::data;
  }
  if (text == "Instruction") {
    return CacheType::instruction;
  }
  if (text == "Unified") {
    return CacheType::unified;
  }
  return CacheType::unknown;
}

std::string cache_label(const CacheLevel& cache) {
  std::string label = "L" + std::to_string(cache.level);
  switch (cache.type) {
    case CacheType::data:
      label += "d";
      break;
    case CacheType::instruction:
      label += "i";
      break;
    case CacheType::unified:
      break;
    case CacheType::unknown:
      label += "?";
      break;
  }
  return label;
}

std::string human_bytes(std::uint64_t bytes) {
  std::ostringstream out;
  out.setf(std::ios::fixed);
  out.precision(1);
  if (bytes >= (1ULL << 30)) {
    out << static_cast<double>(bytes) / (1ULL << 30) << " GiB";
  } else if (bytes >= (1ULL << 20)) {
    out << static_cast<double>(bytes) / (1ULL << 20) << " MiB";
  } else if (bytes >= (1ULL << 10)) {
    out << static_cast<double>(bytes) / (1ULL << 10) << " KiB";
  } else {
    out << bytes << " B";
  }
  return out.str();
}

}  // namespace

std::vector<int> parse_cpu_list(std::string_view text) {
  std::vector<int> cpus;
  std::size_t position = 0;
  while (position < text.size()) {
    const auto comma = text.find(',', position);
    auto token = text.substr(position, comma == std::string_view::npos ? std::string_view::npos
                                                                     : comma - position);
    while (!token.empty() && std::isspace(static_cast<unsigned char>(token.front()))) {
      token.remove_prefix(1);
    }
    while (!token.empty() && std::isspace(static_cast<unsigned char>(token.back()))) {
      token.remove_suffix(1);
    }
    if (!token.empty()) {
      const auto dash = token.find('-');
      if (dash == std::string_view::npos) {
        cpus.push_back(std::stoi(std::string(token)));
      } else {
        int first = std::stoi(std::string(token.substr(0, dash)));
        int last = std::stoi(std::string(token.substr(dash + 1)));
        if (last < first) {
          std::swap(first, last);
        }
        for (int cpu = first; cpu <= last; ++cpu) {
          cpus.push_back(cpu);
        }
      }
    }
    if (comma == std::string_view::npos) {
      break;
    }
    position = comma + 1;
  }
  return cpus;
}

std::string format_cpu_list(const std::vector<int>& cpus) {
  if (cpus.empty()) {
    return {};
  }
  auto sorted = cpus;
  std::sort(sorted.begin(), sorted.end());
  sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());

  std::ostringstream out;
  std::size_t i = 0;
  while (i < sorted.size()) {
    std::size_t j = i;
    while (j + 1 < sorted.size() && sorted[j + 1] == sorted[j] + 1) {
      ++j;
    }
    if (i != 0) {
      out << ',';
    }
    if (i == j) {
      out << sorted[i];
    } else {
      out << sorted[i] << '-' << sorted[j];
    }
    i = j + 1;
  }
  return out.str();
}

Topology Topology::discover() {
  try {
    Topology topology;
    topology.source_ = "linux-sysfs";

    const auto online_text = read_text_file("/sys/devices/system/cpu/online");
    if (!online_text) {
      return simulated("generic-4c8t-single-numa");
    }
    topology.online_cpus_ = parse_cpu_list(*online_text);
    if (topology.online_cpus_.empty()) {
      return simulated("generic-4c8t-single-numa");
    }

    // Cores and packages.
    std::map<std::pair<int, int>, std::vector<int>> core_map;
    for (int cpu : topology.online_cpus_) {
      const std::string base = "/sys/devices/system/cpu/cpu" + std::to_string(cpu) + "/topology/";
      const auto core_id = read_text_file(base + "core_id");
      const auto package_id = read_text_file(base + "physical_package_id");
      if (!core_id || !package_id) {
        continue;
      }
      core_map[{std::stoi(*package_id), std::stoi(*core_id)}].push_back(cpu);
    }
    if (core_map.empty()) {
      return simulated("generic-4c8t-single-numa");
    }
    for (auto& entry : core_map) {
      auto& cpus = entry.second;
      std::sort(cpus.begin(), cpus.end());
      topology.cores_.push_back(CoreInfo{entry.first.first, entry.first.second, cpus});
    }

    // NUMA nodes.
    for (int node = 0;; ++node) {
      const std::string base = "/sys/devices/system/node/node" + std::to_string(node);
      const auto cpulist = read_text_file(base + "/cpulist");
      if (!cpulist) {
        break;
      }
      NumaNodeInfo info;
      info.id = node;
      info.cpus = parse_cpu_list(*cpulist);
      if (const auto meminfo = read_all_text(base + "/meminfo")) {
        const auto position = meminfo->find("MemTotal:");
        if (position != std::string::npos) {
          std::istringstream line(meminfo->substr(position + 9));
          std::uint64_t kib = 0;
          line >> kib;
          info.memory_bytes = kib * 1024;
        }
      }
      topology.numa_nodes_.push_back(std::move(info));
    }
    if (topology.numa_nodes_.empty()) {
      topology.numa_nodes_.push_back(
          NumaNodeInfo{0, topology.online_cpus_, std::uint64_t{0}});
    }

    // Cache hierarchy: deduplicate shared caches.
    for (int cpu : topology.online_cpus_) {
      for (int index = 0;; ++index) {
        const std::string base = "/sys/devices/system/cpu/cpu" + std::to_string(cpu) +
                                 "/cache/index" + std::to_string(index) + "/";
        const auto level = read_text_file(base + "level");
        if (!level) {
          break;
        }
        CacheLevel cache;
        cache.level = std::stoi(*level);
        if (const auto type = read_text_file(base + "type")) {
          cache.type = parse_cache_type(*type);
        }
        if (const auto size = read_text_file(base + "size")) {
          cache.size_bytes = parse_size_with_suffix(*size).value_or(0);
        }
        if (const auto shared = read_text_file(base + "shared_cpu_list")) {
          cache.shared_cpus = parse_cpu_list(*shared);
        }
        const bool duplicate =
            std::any_of(topology.caches_.begin(), topology.caches_.end(),
                        [&cache](const CacheLevel& existing) {
                          return existing.level == cache.level && existing.type == cache.type &&
                                 existing.shared_cpus == cache.shared_cpus;
                        });
        if (!duplicate) {
          topology.caches_.push_back(std::move(cache));
        }
      }
    }

    return topology;
  } catch (...) {
    return simulated("generic-4c8t-single-numa");
  }
}

Topology Topology::simulated(std::string_view preset) {
  Topology topology;
  topology.source_ = "simulated:" + std::string(preset.empty() ? "generic-4c8t-single-numa" : preset);
  const std::string name = preset.empty() ? "generic-4c8t-single-numa" : std::string(preset);

  if (name == "single-core") {
    topology.online_cpus_ = {0};
    topology.cores_.push_back(CoreInfo{0, 0, {0}});
    topology.numa_nodes_.push_back(NumaNodeInfo{0, {0}, std::uint64_t{16} << 30});
    topology.caches_.push_back(CacheLevel{1, CacheType::data, 32 << 10, {0}});
    topology.caches_.push_back(CacheLevel{2, CacheType::unified, 256 << 10, {0}});
    topology.caches_.push_back(CacheLevel{3, CacheType::unified, 8 << 20, {0}});
    return topology;
  }

  if (name == "generic-4c8t-single-numa") {
    for (int cpu = 0; cpu < 8; ++cpu) {
      topology.online_cpus_.push_back(cpu);
    }
    for (int core = 0; core < 4; ++core) {
      topology.cores_.push_back(CoreInfo{0, core, {core, core + 4}});
      const std::vector<int> siblings{core, core + 4};
      topology.caches_.push_back(CacheLevel{1, CacheType::data, 32 << 10, siblings});
      topology.caches_.push_back(CacheLevel{1, CacheType::instruction, 32 << 10, siblings});
      topology.caches_.push_back(CacheLevel{2, CacheType::unified, 256 << 10, siblings});
    }
    topology.caches_.push_back(
        CacheLevel{3, CacheType::unified, 8 << 20, topology.online_cpus_});
    topology.numa_nodes_.push_back(
        NumaNodeInfo{0, topology.online_cpus_, std::uint64_t{16} << 30});
    return topology;
  }

  if (name == "dual-socket-numa") {
    for (int cpu = 0; cpu < 16; ++cpu) {
      topology.online_cpus_.push_back(cpu);
    }
    for (int package = 0; package < 2; ++package) {
      std::vector<int> package_cpus;
      for (int core = 0; core < 8; ++core) {
        const int cpu = package * 8 + core;
        package_cpus.push_back(cpu);
        topology.cores_.push_back(CoreInfo{package, core, {cpu}});
        topology.caches_.push_back(CacheLevel{1, CacheType::data, 48 << 10, {cpu}});
        topology.caches_.push_back(CacheLevel{2, CacheType::unified, 512 << 10, {cpu}});
      }
      topology.caches_.push_back(CacheLevel{3, CacheType::unified, 16 << 20, package_cpus});
      topology.numa_nodes_.push_back(
          NumaNodeInfo{package, package_cpus, std::uint64_t{32} << 30});
    }
    return topology;
  }

  throw CalderaError("unknown simulated topology: " + name);
}

std::size_t Topology::package_count() const noexcept {
  std::set<int> packages;
  for (const auto& core : cores_) {
    packages.insert(core.package_id);
  }
  return packages.size();
}

std::vector<int> Topology::distinct_physical_cpus() const {
  std::vector<int> result;
  result.reserve(cores_.size());
  for (const auto& core : cores_) {
    if (!core.logical_cpus.empty()) {
      result.push_back(core.logical_cpus.front());
    }
  }
  std::sort(result.begin(), result.end());
  return result;
}

std::string Topology::describe() const {
  std::ostringstream out;
  out << "Topology[" << source_ << "]: " << logical_cpu_count() << " logical CPUs, "
      << physical_core_count() << " physical cores, " << package_count() << " package(s), "
      << numa_nodes_.size() << " NUMA node(s)\n";
  for (const auto& node : numa_nodes_) {
    out << "  NUMA node " << node.id << ": cpus=" << format_cpu_list(node.cpus)
        << " memory=" << human_bytes(node.memory_bytes) << "\n";
  }
  for (const auto& core : cores_) {
    out << "  package " << core.package_id << " core " << core.core_id
        << ": cpus=" << format_cpu_list(core.logical_cpus) << "\n";
  }
  for (const auto& cache : caches_) {
    out << "  cache " << cache_label(cache) << " " << human_bytes(cache.size_bytes)
        << ": shared by " << format_cpu_list(cache.shared_cpus) << "\n";
  }
  return out.str();
}

bool pin_current_thread_to_cpu(int cpu) {
#if defined(__linux__)
  cpu_set_t set;
  CPU_ZERO(&set);
  CPU_SET(cpu, &set);
  return pthread_setaffinity_np(pthread_self(), sizeof(set), &set) == 0;
#else
  (void)cpu;
  return false;
#endif
}

}  // namespace caldera
