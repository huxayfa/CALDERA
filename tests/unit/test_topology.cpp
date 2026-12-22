#include "caldera/topology.hpp"
#include "test_framework.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

using namespace caldera;

namespace {

bool contains(const std::vector<int>& values, int value) {
  return std::find(values.begin(), values.end(), value) != values.end();
}

}  // namespace

CALDERA_TEST(cpu_list_parsing_and_formatting) {
  const auto parsed = parse_cpu_list("0-3,6,8-9\n");
  CHECK(parsed == (std::vector<int>{0, 1, 2, 3, 6, 8, 9}));
  CHECK_EQ(format_cpu_list(parsed), std::string("0-3,6,8-9"));
  CHECK_EQ(format_cpu_list({}), std::string(""));
}

CALDERA_TEST(discovered_topology_is_consistent) {
  const auto topology = Topology::discover();
  CHECK(!topology.source().empty());
  CHECK(topology.logical_cpu_count() > 0);
  CHECK(topology.physical_core_count() > 0);

  std::set<int> seen;
  for (const auto& core : topology.cores()) {
    CHECK(!core.logical_cpus.empty());
    for (const int cpu : core.logical_cpus) {
      CHECK(contains(topology.online_cpus(), cpu));
      CHECK(seen.insert(cpu).second);  // each logical CPU appears in one core
    }
  }

  for (const auto& node : topology.numa_nodes()) {
    for (const int cpu : node.cpus) {
      CHECK(contains(topology.online_cpus(), cpu));
    }
  }

  for (const auto& cache : topology.caches()) {
    for (const int cpu : cache.shared_cpus) {
      CHECK(contains(topology.online_cpus(), cpu));
    }
  }

  CHECK(!topology.distinct_physical_cpus().empty());
  CHECK_EQ(topology.describe().rfind("Topology[", 0), std::size_t{0});
}

CALDERA_TEST(simulated_presets_have_expected_shape) {
  const auto generic = Topology::simulated("generic-4c8t-single-numa");
  CHECK_EQ(generic.logical_cpu_count(), std::size_t{8});
  CHECK_EQ(generic.physical_core_count(), std::size_t{4});
  CHECK_EQ(generic.numa_nodes().size(), std::size_t{1});
  CHECK_EQ(generic.package_count(), std::size_t{1});
  CHECK_EQ(generic.distinct_physical_cpus().size(), std::size_t{4});

  const auto dual = Topology::simulated("dual-socket-numa");
  CHECK_EQ(dual.logical_cpu_count(), std::size_t{16});
  CHECK_EQ(dual.package_count(), std::size_t{2});
  CHECK_EQ(dual.numa_nodes().size(), std::size_t{2});

  const auto single = Topology::simulated("single-core");
  CHECK_EQ(single.logical_cpu_count(), std::size_t{1});
  CHECK_EQ(single.physical_core_count(), std::size_t{1});
}

CALDERA_TEST(unknown_simulated_preset_throws) {
  bool threw = false;
  try {
    (void)Topology::simulated("no-such-topology");
  } catch (const CalderaError&) {
    threw = true;
  }
  CHECK(threw);
}
