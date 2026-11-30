#!/bin/bash
# Host unit test for src/hw/display_geom.h (SH8601 pushRect alignment & strip slicing).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT/tools/sim/build"
mkdir -p "$BUILD_DIR"

clang++ -std=c++17 -O2 -Wall -Wextra -Werror \
  -I"$ROOT/src" \
  "$ROOT/tools/test_display_geom.cpp" \
  -o "$BUILD_DIR/test_display_geom"

"$BUILD_DIR/test_display_geom"
