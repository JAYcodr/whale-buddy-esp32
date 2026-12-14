#!/bin/bash
# 编译并运行主机动效探测工具（JSONL 轨迹 + 胶片图 + 洋葱皮热力图 + 不变量断言）。
# 用法：
#   bash tools/sim/motion_probe.sh                     # 全场景 + 生成胶片/热力图
#   bash tools/sim/motion_probe.sh --no-images         # 仅跑轨迹与断言（check_all.sh 用）
#   bash tools/sim/motion_probe.sh --scenario quota_sweep
#   NOVA_SIM_ASAN=1 bash tools/sim/motion_probe.sh --no-images
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"

EXTRA_FLAGS=()
if [ "${NOVA_SIM_ASAN:-0}" = "1" ]; then
  BUILD_DIR="$ROOT/tools/sim/build/asan"
  EXTRA_FLAGS=(-g -fsanitize=address,undefined -fno-omit-frame-pointer)
else
  BUILD_DIR="$ROOT/tools/sim/build"
fi
mkdir -p "$BUILD_DIR"

GFX_SRC="$ROOT/lib/GFX_Library_for_Arduino/src"
AAFONT_CPP="$ROOT/src/ui/aafont_data.cpp"
AAFONT_O="$BUILD_DIR/aafont_data.o"

if [ ! -f "$AAFONT_O" ] || [ "$AAFONT_CPP" -nt "$AAFONT_O" ]; then
  clang++ -std=c++17 -O2 -funsigned-char ${EXTRA_FLAGS[@]+"${EXTRA_FLAGS[@]}"} \
    -DNOVA_HOST_SIM -I"$ROOT/src" -c "$AAFONT_CPP" -o "$AAFONT_O"
fi

# 探针源码自身启用 -Wall -Wextra -Werror；其余固件文件沿用 sim/run.sh 的编译参数避免刷屏。
clang++ -std=c++17 -O2 -Wall -Wextra -Werror -funsigned-char ${EXTRA_FLAGS[@]+"${EXTRA_FLAGS[@]}"} \
  -DNOVA_HOST_SIM \
  -I"$ROOT/tools/sim/compat" \
  -I"$ROOT/src" \
  -I"$GFX_SRC" \
  -c "$ROOT/tools/sim/motion_probe.cpp" -o "$BUILD_DIR/motion_probe.o"

clang++ -std=c++17 -O2 -funsigned-char ${EXTRA_FLAGS[@]+"${EXTRA_FLAGS[@]}"} \
  -DNOVA_HOST_SIM \
  -I"$ROOT/tools/sim/compat" \
  -I"$ROOT/src" \
  -I"$GFX_SRC" \
  "$GFX_SRC/Arduino_G.cpp" \
  "$GFX_SRC/Arduino_GFX.cpp" \
  "$GFX_SRC/canvas/Arduino_Canvas.cpp" \
  "$AAFONT_O" \
  "$ROOT/src/anim/nva.cpp" \
  "$ROOT/src/model/settings.cpp" \
  "$ROOT/src/model/state.cpp" \
  "$ROOT/src/model/rank_view.cpp" \
  "$ROOT/src/ui/theme.cpp" \
  "$ROOT/src/ui/icons_data.cpp" \
  "$ROOT/src/ui/page_home.cpp" \
  "$ROOT/src/ui/page_quota.cpp" \
  "$ROOT/src/ui/page_rank.cpp" \
  "$ROOT/src/ui/page_detail.cpp" \
  "$ROOT/src/ui/page_settings.cpp" \
  "$ROOT/src/ui/page_approval.cpp" \
  "$ROOT/src/ui/page_tokens.cpp" \
  "$ROOT/src/ui/page_chat.cpp" \
  "$ROOT/src/ui/page_dictate.cpp" \
  "$ROOT/src/ui/nav.cpp" \
  "$ROOT/src/ui/transition.cpp" \
  "$ROOT/src/ui/themes/"*/*.cpp \
  "$BUILD_DIR/motion_probe.o" \
  -lz \
  -o "$BUILD_DIR/motion_probe"

OUT_DIR="$ROOT/tools/sim/out/motion"
NO_REPORT=0
NEXT_IS_OUT=0
for arg in "$@"; do
  if [ "$NEXT_IS_OUT" = "1" ]; then
    OUT_DIR="$arg"
    NEXT_IS_OUT=0
    continue
  fi
  case "$arg" in
    --no-images|--list|-h|--help) NO_REPORT=1 ;;
    --out) NEXT_IS_OUT=1 ;;
  esac
done

"$BUILD_DIR/motion_probe" "$@"

if [ "$NO_REPORT" = "0" ]; then
  python3 "$ROOT/tools/sim/render_motion_report.py" "$OUT_DIR"
fi
