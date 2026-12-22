#!/usr/bin/env bash
# Build and run the test suite under ASan, UBSan and TSan.
#
# TSan runs the concurrency-focused tests only (the stress suite is too slow
# under instrumentation); ASan/UBSan run everything except the stress suite.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

# The sanitizer runtime must come from a compiler that ships one. On systems
# where the GCC sanitizer libraries are incomplete, set CALDERA_SAN_CXX=clang++.
CXX_COMPILER="${CALDERA_SAN_CXX:-c++}"

for sanitizer in address undefined thread; do
  BUILD="$ROOT/build/$sanitizer"
  echo "=== $sanitizer ($CXX_COMPILER) ==="
  cmake -S "$ROOT" -B "$BUILD" -G Ninja \
    -DCMAKE_CXX_COMPILER="$CXX_COMPILER" \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCALDERA_SANITIZER="$sanitizer" >/dev/null
  cmake --build "$BUILD" -j "$(nproc)"

  # The stress suite is too slow under instrumentation; it is covered by the
  # plain Release build.
  ctest --test-dir "$BUILD" -E test_stress --output-on-failure
done
