# Topology Abstraction

## 1. Model

```text
Topology
├── online_cpus: logical CPU ids
├── cores: (package_id, core_id) → logical CPUs (SMT siblings)
├── numa_nodes: id → CPUs + memory bytes
└── caches: (level, type, size) → shared logical CPUs
```

The model is intentionally small: enough to place workers on distinct physical cores, to
understand SMT sharing, cache sharing and NUMA domains, and to feed placement experiments.
Accelerators are not modeled in v0.

## 2. Discovery

On Linux, `Topology::discover()` reads sysfs:

- `/sys/devices/system/cpu/online`
- `/sys/devices/system/cpu/cpuN/topology/{core_id, physical_package_id}`
- `/sys/devices/system/node/nodeN/{cpulist, meminfo}`
- `/sys/devices/system/cpu/cpuN/cache/indexM/{level, type, size, shared_cpu_list}`

Everything is parsed defensively. If sysfs is unavailable (other OS, container without `/sys`), the
topology falls back to a **simulated** preset and the `source()` string says so. No code path
assumes a particular machine.

Public helpers `parse_cpu_list("0-3,6,8-9")` and `format_cpu_list(...)` are tested directly.

## 3. Simulated topologies

| Preset | Shape |
|---|---|
| `single-core` | 1 CPU |
| `generic-4c8t-single-numa` | 1 package, 4 cores × SMT-2, L3 shared, 1 NUMA node |
| `dual-socket-numa` | 2 packages, 8 cores each, 2 NUMA nodes, L3 per socket |

Simulated topologies exist to test placement logic and to document how the scheduler *would*
behave on larger machines. Results obtained with them are labeled "simulated" and never reported
as measurements of real NUMA effects.

## 4. Affinity

`pin_current_thread_to_cpu(int cpu)` uses `pthread_setaffinity_np` on Linux and returns `false`
where unsupported or rejected. Pinning is best-effort: a failed pin does not fail the runtime.
When `Config::pin_workers` is true, worker `w` is placed on `distinct_physical_cpus()[w % count]`
(one logical CPU per physical core, so SMT siblings are avoided until workers exceed physical
cores). The pinning experiment compares pinned and unpinned scaling curves.

## 5. This host

Discovered as a single-socket, single-NUMA-node, 4-core SMT-2 machine with 6 MiB L3. The topology
tests validate the discovered structure for internal consistency (cores partition the online
CPUs, NUMA nodes partition the CPUs, caches reference online CPUs) instead of hard-coding the
laptop's shape.

## 6. Limitations

- CPU frequency domains and heterogeneous cores (P/E cores) are not modeled yet.
- Memory bandwidth per NUMA node is not measured by the topology layer.
- On this host, NUMA-aware scheduling can only be unit-tested, not evaluated.
