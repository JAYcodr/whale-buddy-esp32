#!/bin/bash
# Host unit test for src/ui/easing.h and src/ui/transition.cpp (all 7 TransKind pixel math).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT/tools/sim/build"
GFX_SRC="$ROOT/lib/GFX_Library_for_Arduino/src"
AAFONT_CPP="$ROOT/src/ui/aafont_data.cpp"
AAFONT_O="$BUILD_DIR/aafont_data.o"
mkdir -p "$BUILD_DIR"

if [ ! -f "$AAFONT_O" ] || [ "$AAFONT_CPP" -nt "$AAFONT_O" ]; then
  clang++ -std=c++17 -O2 -funsigned-char -DNOVA_HOST_SIM -I"$ROOT/src" -c "$AAFONT_CPP" -o "$AAFONT_O"
fi

clang++ -std=c++17 -O2 -Wall -Wextra -Werror -funsigned-char -DNOVA_HOST_SIM \
  -I"$ROOT/tools/sim/compat" \
  -I"$ROOT/src" \
  -I"$GFX_SRC" \
  -c "$ROOT/tools/test_motion_easing.cpp" -o "$BUILD_DIR/test_motion_easing.o"

clang++ -std=c++17 -O2 -funsigned-char -DNOVA_HOST_SIM \
  -I"$ROOT/tools/sim/compat" \
  -I"$ROOT/src" \
  -I"$GFX_SRC" \
  "$GFX_SRC/Arduino_G.cpp" \
  "$GFX_SRC/Arduino_GFX.cpp" \
  "$GFX_SRC/canvas/Arduino_Canvas.cpp" \
  "$AAFONT_O" \
  "$ROOT/src/ui/theme.cpp" \
  "$ROOT/src/ui/transition.cpp" \
  "$BUILD_DIR/test_motion_easing.o" \
  -o "$BUILD_DIR/test_motion_easing"

"$BUILD_DIR/test_motion_easing"
