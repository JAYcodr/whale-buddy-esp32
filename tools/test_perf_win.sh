#!/bin/bash
# Host unit tests for perf_win.h（窗口统计）与 perf_plan.h（矩阵步骤表）。
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT/tools/sim/build"
GFX_SRC="$ROOT/lib/GFX_Library_for_Arduino/src"
mkdir -p "$BUILD_DIR"

clang++ -std=c++17 -O2 -Wall -Wextra -Werror -DNOVA_HOST_SIM \
  -I"$ROOT/tools/sim/compat" \
  -I"$ROOT/src" \
  -I"$GFX_SRC" \
  "$ROOT/tools/test_perf_win.cpp" \
  -o "$BUILD_DIR/test_perf_win"

"$BUILD_DIR/test_perf_win"
