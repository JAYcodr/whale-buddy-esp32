#!/bin/bash
# 一条命令跑完项目回归。任一硬性检查失败即 exit 1。
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

# git worktree 下不会复制 host-plugin/node_modules（ESM 不认 NODE_PATH），
# 临时软链主仓依赖并在脚本退出时自动清理，确保 state payload / junit 均可通过且不污染工作树。
TMP_NM_LINK=""
cleanup_worktree_links() {
  if [ -n "$TMP_NM_LINK" ] && [ -L "$TMP_NM_LINK" ]; then
    rm -f "$TMP_NM_LINK"
  fi
}
trap cleanup_worktree_links EXIT

if [ ! -e "$ROOT/host-plugin/node_modules" ]; then
  COMMON_GIT="$(git -C "$ROOT" rev-parse --git-common-dir 2>/dev/null || true)"
  if [ -n "$COMMON_GIT" ]; then
    case "$COMMON_GIT" in
      /*) MAIN_ROOT="$(cd "$COMMON_GIT/.." && pwd)" ;;
      *)  MAIN_ROOT="$(cd "$ROOT/$COMMON_GIT/.." && pwd)" ;;
    esac
    if [ -d "$MAIN_ROOT/host-plugin/node_modules" ]; then
      ln -s "$MAIN_ROOT/host-plugin/node_modules" "$ROOT/host-plugin/node_modules"
      TMP_NM_LINK="$ROOT/host-plugin/node_modules"
    fi
  fi
fi

TOTAL=0
PASS=0
OUT=""

run_step() {
  local label="$1"
  shift
  TOTAL=$((TOTAL + 1))
  if ! OUT=$("$@" 2>&1); then
    echo "FAIL: $label"
    echo "$OUT"
    echo "FAIL $PASS/$TOTAL"
    exit 1
  fi
  PASS=$((PASS + 1))
  echo "PASS: $label"
}

num_checked() {   # 从 "N checks, ..." / "N checks passed" 里取 N
  echo "$OUT" | grep -oE '[0-9]+ checks' | head -1 | grep -oE '[0-9]+'
}

run_step "battery"  bash tools/test_battery.sh
BATTERY_N=$(num_checked)

run_step "aod"      bash tools/test_aod.sh
AOD_N=$(num_checked)

run_step "proto"    bash tools/test_proto.sh
PROTO_N=$(num_checked)

run_step "settings" bash tools/test_settings.sh
SETTINGS_N=$(num_checked)

run_step "display geom" bash tools/test_display_geom.sh
GEOM_N=$(num_checked)

run_step "motion easing" bash tools/test_motion_easing.sh
EASING_N=$(num_checked)

run_step "runtime policies" bash tools/test_runtime_policies.sh
POLICY_N=$(num_checked)

# 性能记录的算术与跑单表：直方图/分位/矩阵覆盖，改这俩文件必须重新过门禁。
run_step "perf model" bash tools/test_perf_win.sh
PERF_N=$(num_checked)

# 三份不需要真机或 broker 的自动化自检：状态载荷、录音重组、飞行记录仪解析。
run_step "state payload" node tools/verify_state_payload.mjs
run_step "rec self-test"  node tools/rec_receiver.mjs --self-test
run_step "trace probe"   python3 tools/trace_probe.py --self-test
run_step "perf probe"    python3 tools/perf_probe.py analyze --self-test

# 直接调 node --test 而不是 npm test，既更快又避免受限环境里 npm 写 ~/.npm 缓存报错。
run_step "junit"    bash -c 'cd host-plugin && node --test'
# 兼容 TAP（"# tests 68"）与 Node 22+/25 spec（"ℹ tests 68"）两种汇总行。
JUNIT_N=$(echo "$OUT" | grep -oE '(#|ℹ) tests [0-9]+' | grep -oE '[0-9]+' | head -1)

# 音效参数表必须是 JSON 的忠实投影：改了 sfx_table.json 忘了跑生成器会在这里拦住。
run_step "sfx table" python3 tools/assets/gen_sfx_cues.py --check

run_step "sim"      bash tools/sim/check.sh

run_motion_probe_checks() {
  local tmp_out
  tmp_out="$(mktemp -d "${TMPDIR:-/tmp}/nova-motion.XXXXXX")"
  trap 'rm -rf "$tmp_out"' RETURN
  bash "$ROOT/tools/sim/motion_probe.sh" --no-images --out "$tmp_out"
}
run_step "motion probe" run_motion_probe_checks
MOTION_N=$(num_checked)

# 文档链接巡检：现役文档里的相对链接 / 图片必须存在（归档文档不校验）。
run_step "docs links" python3 tools/lint_docs_links.py

# 烧屏巡检只警告，不计入失败。
bash tools/lint_burn_offset.sh || true
PASS=$((PASS + 1)); TOTAL=$((TOTAL + 1))

# 裸 368：只许出现在 src/boards/（以及两个定义/协议豁免点）。
NAKED=$(grep -rnw "368" src --include='*.cpp' --include='*.h' \
  | grep -v '^src/boards/' \
  | grep -v '^src/ui/canvas.h:' \
  | grep -v '^src/net/proto.cpp:' \
  | grep -vE ':[0-9]+:[[:space:]]*//' || true)
TOTAL=$((TOTAL + 1))
if [ -n "$NAKED" ]; then
  echo "FAIL: naked 368 in src/"
  echo "$NAKED"
  echo "FAIL $PASS/$TOTAL"
  exit 1
fi
PASS=$((PASS + 1))
echo "PASS: naked 368"

# 分层依赖检查：model/ 禁引硬件/UI/网络/Arduino，hw/ 禁引 UI/网络/应用层。
LAYER_BAD=$( {
  grep -rnE '^#include[[:space:]]+["<](hw/|ui/|net/|app/|Arduino\.h|Arduino_GFX)' src/model --include='*.cpp' --include='*.h' || true
  grep -rnE '^#include[[:space:]]+["<](ui/|net/|app/)' src/hw --include='*.cpp' --include='*.h' || true
} )
TOTAL=$((TOTAL + 1))
if [ -n "$LAYER_BAD" ]; then
  echo "FAIL: layering violation"
  echo "$LAYER_BAD"
  echo "FAIL $PASS/$TOTAL"
  exit 1
fi
PASS=$((PASS + 1))
echo "PASS: layering"

# src/app/ 单文件行数红线（<= 500 行）；既有历史大文件仅打印提醒。
if [ -d src/app ]; then
  APP_BIG=$(wc -l src/app/*.cpp src/app/*.h 2>/dev/null | awk '$1 > 500 && $2 != "total" { print $0 }' || true)
  TOTAL=$((TOTAL + 1))
  if [ -n "$APP_BIG" ]; then
    echo "FAIL: src/app/ file exceeds 500 lines"
    echo "$APP_BIG"
    echo "FAIL $PASS/$TOTAL"
    exit 1
  fi
  PASS=$((PASS + 1))
  echo "PASS: app size"
fi

BASELINE_N=$(wc -l < tools/sim/baseline.txt | tr -d ' ')
echo "PASS $PASS/$TOTAL · proto $PROTO_N · battery $BATTERY_N · aod $AOD_N · settings $SETTINGS_N · geom $GEOM_N · easing $EASING_N · policy $POLICY_N · perf $PERF_N · motion $MOTION_N · junit $JUNIT_N · baseline $BASELINE_N/$BASELINE_N"
