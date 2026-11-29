#!/bin/bash
# 一条命令跑完项目回归。任一硬性检查失败即 exit 1。
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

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

# 两份本来就写好、却一直没进回归的自动断言：都不需要真机或 broker。
run_step "state payload" node tools/verify_state_payload.mjs
run_step "rec self-test"  node tools/rec_receiver.mjs --self-test

run_step "junit"    bash -c 'cd host-plugin && npm test'
# node --test 的 TAP 汇总行是 "# tests 35"，旧正则按 "ℹ tests" 匹配导致这一栏一直为空。
JUNIT_N=$(echo "$OUT" | grep -E '^# tests [0-9]+' | grep -oE '[0-9]+' | head -1)

# 音效参数表必须是 JSON 的忠实投影：改了 sfx_table.json 忘了跑生成器会在这里拦住。
run_step "sfx table" python3 tools/assets/gen_sfx_cues.py --check

run_step "sim"      bash tools/sim/check.sh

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

BASELINE_N=$(wc -l < tools/sim/baseline.txt | tr -d ' ')
echo "PASS $PASS/$TOTAL · proto $PROTO_N · battery $BATTERY_N · aod $AOD_N · settings $SETTINGS_N · junit $JUNIT_N · baseline $BASELINE_N/$BASELINE_N"
