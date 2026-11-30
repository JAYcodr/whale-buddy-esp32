#!/bin/bash
# Host unit tests for frame_policy.h, anim_arbiter.h, flight_recorder.h, gesture_injector.h.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT/tools/sim/build"
GFX_SRC="$ROOT/lib/GFX_Library_for_Arduino/src"
mkdir -p "$BUILD_DIR"

clang++ -std=c++17 -O2 -Wall -Wextra -Werror -DNOVA_HOST_SIM \
  -I"$ROOT/tools/sim/compat" \
  -I"$ROOT/src" \
  -I"$GFX_SRC" \
  "$ROOT/tools/test_runtime_policies.cpp" \
  -o "$BUILD_DIR/test_runtime_policies"

"$BUILD_DIR/test_runtime_policies"
