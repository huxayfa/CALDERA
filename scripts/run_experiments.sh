#!/usr/bin/env bash
# Build Release, run the standard benchmark matrix, store raw results and a report.
#
# Usage: scripts/run_experiments.sh [config.env]
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CONFIG="${1:-$ROOT/experiments/configurations/vertical-slice.env}"

# shellcheck disable=SC1090
source "$CONFIG"

BUILD="${CALDERA_BUILD_DIR:-$ROOT/build/release}"
cmake -S "$ROOT" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$BUILD" -j "$(nproc)"

STAMP="${CALDERA_RUN_STAMP:-$(date +%Y%m%d-%H%M%S)}"
OUT="$ROOT/experiments/raw/$STAMP"
mkdir -p "$OUT"

{
  echo "run: $STAMP"
  echo "config: $CONFIG"
  echo "kernel: $(uname -sr)"
  echo "compiler: $(c++ --version | head -1)"
  echo "cmake: $(cmake --version | head -1)"
  echo "governor: $(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor 2>/dev/null || echo unknown)"
  echo "config contents:"
  cat "$CONFIG"
  echo
  lscpu
} >"$OUT/machine.txt" 2>&1

BENCH="$BUILD/benchmarks"

echo "running matmul..."
"$BENCH/bench_matmul" --workers "$CALDERA_WORKERS" --reps "$CALDERA_REPS" \
  --warmup "$CALDERA_WARMUP" --size "$CALDERA_MATMUL_SIZE" --out "$OUT/matmul.csv" \
  >"$OUT/matmul.stdout.log"

echo "running stream..."
"$BENCH/bench_stream" --workers "$CALDERA_WORKERS" --reps "$CALDERA_REPS" \
  --warmup "$CALDERA_WARMUP" --size "$CALDERA_STREAM_SIZE" --out "$OUT/stream.csv" \
  >"$OUT/stream.stdout.log"

echo "running allocator..."
"$BENCH/bench_allocator" --reps "$CALDERA_REPS" --warmup "$CALDERA_WARMUP" \
  --out "$OUT/allocator.csv" >"$OUT/allocator.stdout.log"

echo "running scheduling..."
"$BENCH/bench_scheduling" --workers "$CALDERA_WORKERS" --reps "$CALDERA_REPS" \
  --warmup "$CALDERA_WARMUP" --size "$CALDERA_SCHED_TASKS" --out "$OUT/scheduling.csv" \
  >"$OUT/scheduling.stdout.log"

python3 "$ROOT/experiments/analysis/analyze.py" "$OUT" --out "$OUT/report.md"

echo
echo "results: $OUT"
